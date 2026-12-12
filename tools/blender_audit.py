# Проверка файла .glb в Blender: что лежит в файле и что из него получает Blender.
#
# Запуск (Blender без окна):
#   /Applications/Blender.app/Contents/MacOS/Blender --background --python tools/blender_audit.py -- build/export/Death.glb
#
# Что проверяет:
#   числа   — вершин и треугольников в файле и после импорта должно быть поровну
#             (треугольники-двойники на тех же трёх вершинах Blender сливает, они считаются за один);
#   повторы — меш, стоящий в сцене много раз, должен лежать в файле один раз (в Blender это связанные копии);
#             отдельно ищутся одинаковые по содержимому меши и картинки, записанные в файл дважды;
#   лишнее  — материалы и картинки, на которые никто не ссылается, и висящие вершины.
# Код возврата 1, если числа не сошлись или есть висящие вершины.
import hashlib
import json
import struct
import sys

import bpy
import bmesh  # после bpy: вне Blender модуль появляется только так
import numpy  # идёт в поставке Blender

MEGABYTE = 1024 * 1024


def read_glb(path):
    """Файл .glb: описание сцены (JSON) и двоичный блок с вершинами и картинками."""
    with open(path, "rb") as file:
        data = file.read()
    if data[:4] != b"glTF":
        raise SystemExit(f"{path}: это не файл .glb")
    json_length = struct.unpack_from("<I", data, 12)[0]
    scene = json.loads(data[20:20 + json_length])
    return scene, data[20 + json_length + 8:], len(data)


def view_bytes(scene, binary, view_index):
    view = scene["bufferViews"][view_index]
    start = view.get("byteOffset", 0)
    return binary[start:start + view["byteLength"]]


def repeated(digests):
    """Сколько лишних копий среди одинаковых по содержимому и сколько байт они занимают."""
    seen, copies, wasted = set(), 0, 0
    for digest, size in digests:
        if digest in seen:
            copies += 1
            wasted += size
        seen.add(digest)
    return copies, wasted


def file_summary(scene, binary, size):
    """Сколько в файле вершин и треугольников (без двойников), на что уходит место и что записано дважды."""
    accessors, meshes = scene.get("accessors", []), scene.get("meshes", [])
    images = [view_bytes(scene, binary, image["bufferView"]) for image in scene.get("images", []) if "bufferView" in image]

    vertices, triangles, twins, counted, mesh_digests = 0, 0, 0, set(), []
    for mesh in meshes:
        digest, mesh_size, corners = hashlib.sha1(), 0, []
        for primitive in mesh["primitives"]:
            position = primitive["attributes"]["POSITION"]
            if position not in counted:  # куски одной части делят вершины: считаем их один раз
                counted.add(position)
                vertices += accessors[position]["count"]
            triangles += accessors[primitive["indices"]]["count"] // 3
            for accessor in (position, primitive["indices"]):
                chunk = view_bytes(scene, binary, accessors[accessor]["bufferView"])
                digest.update(chunk)
                mesh_size += len(chunk)
            indices = numpy.frombuffer(chunk, dtype="<u2").reshape(-1, 3).astype(numpy.int64)
            corners.append(numpy.sort(indices, axis=1) + position * 100000)  # вершины разных кусков не путаем
        mesh_digests.append((digest.hexdigest(), mesh_size))
        # двойники — треугольники на тех же трёх вершинах (обычно вторая сторона той же грани);
        # Blender при импорте оставляет из них один
        together = numpy.concatenate(corners)
        twins += len(together) - len(numpy.unique(together, axis=0))

    nodes = [node for node in scene.get("nodes", []) if "mesh" in node]
    used_materials = {p.get("material") for mesh in meshes for p in mesh["primitives"]}
    used_textures = {slot["index"] for material in scene.get("materials", [])
                     for slot in (material.get("pbrMetallicRoughness", {}).get("baseColorTexture"),
                                  material.get("normalTexture"), material.get("emissiveTexture")) if slot}
    image_bytes = sum(len(image) for image in images)
    same_meshes, mesh_waste = repeated(mesh_digests)
    same_images, image_waste = repeated([(hashlib.sha1(image).hexdigest(), len(image)) for image in images])

    print(f"Файл: {size / MEGABYTE:.2f} МБ, из них картинки {image_bytes / MEGABYTE:.2f} МБ ({100 * image_bytes / size:.0f}%)")
    print(f"  узлов с мешем {len(nodes)}, мешей {len(meshes)}, материалов {len(scene.get('materials', []))}, картинок {len(images)}")
    print(f"  вершин {vertices}, треугольников {triangles}, из них двойников на тех же вершинах {twins}")
    print(f"  меш стоит в сцене больше одного раза: {len(nodes) - len({node['mesh'] for node in nodes})} узлов-повторов")
    print(f"  одинаковых мешей записано дважды: {same_meshes} ({mesh_waste / MEGABYTE:.2f} МБ)")
    print(f"  одинаковых картинок записано дважды: {same_images} ({image_waste / MEGABYTE:.2f} МБ)")
    print(f"  материалов без меша: {len(scene.get('materials', [])) - len(used_materials - {None})}, "
          f"текстур без материала: {len(scene.get('textures', [])) - len(used_textures)}")
    return vertices, triangles - twins


def blender_summary(path):
    """Импорт в Blender и подсчёт того, что получилось. Меш, общий для многих объектов, считается один раз."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=path)

    objects = [obj for obj in bpy.context.scene.objects if obj.type == "MESH"]
    vertices = triangles = loose = seams = 0
    for mesh in {obj.data for obj in objects}:
        work = bmesh.new()
        work.from_mesh(mesh)
        bmesh.ops.triangulate(work, faces=work.faces[:])
        triangles += len(work.faces)
        loose += sum(1 for vertex in work.verts if not vertex.link_faces)
        before = len(work.verts)
        bmesh.ops.remove_doubles(work, verts=work.verts[:], dist=1e-6)
        seams += before - len(work.verts)
        work.free()
        vertices += len(mesh.vertices)

    unique = len({obj.data for obj in objects})
    print("Blender после импорта:")
    print(f"  объектов {len(objects)}, мешей {unique}, связанных копий {len(objects) - unique}")
    print(f"  вершин {vertices}, треугольников {triangles}, висящих {loose}, совпадающих на швах {seams}")
    print(f"  материалов {len(bpy.data.materials)}, картинок {len([i for i in bpy.data.images if i.size[0]])}")
    return vertices, triangles, loose


def main():
    arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    if len(arguments) != 1:
        raise SystemExit("Нужен один аргумент: путь к файлу .glb")
    path = arguments[0]

    scene, binary, size = read_glb(path)
    file_vertices, file_triangles = file_summary(scene, binary, size)
    vertices, triangles, loose = blender_summary(path)

    same = (vertices, triangles) == (file_vertices, file_triangles)
    print("Итог: " + ("числа в файле и в Blender совпали" if same else
                      f"НЕ СОВПАЛО: в файле {file_vertices} вершин и {file_triangles} треугольников без двойников, "
                      f"в Blender {vertices} и {triangles}")
          + (f"; висящих вершин {loose}" if loose else "; висящих вершин нет"))
    sys.exit(0 if same and loose == 0 else 1)


main()
