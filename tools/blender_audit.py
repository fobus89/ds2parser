# Проверка файла .glb в Blender: что лежит в файле и что из него получает Blender.
#
# Запуск (Blender без окна):
#   /Applications/Blender.app/Contents/MacOS/Blender --background --python tools/blender_audit.py -- build/export/Death.glb
#
# Сверяет число вершин и треугольников в файле с тем, что получилось после импорта,
# ищет висящие вершины и печатает состав файла. Код возврата 1, если числа не сошлись.
import json
import struct
import sys

import bpy
import bmesh  # после bpy: вне Blender модуль появляется только так


def read_glb(path):
    """Заголовок .glb: описание сцены (JSON) и размер файла."""
    with open(path, "rb") as file:
        data = file.read()
    if data[:4] != b"glTF":
        raise SystemExit(f"{path}: это не файл .glb")
    json_length = struct.unpack_from("<I", data, 12)[0]
    return json.loads(data[20:20 + json_length]), len(data), json_length


def file_summary(scene, size, json_length):
    """Сколько в файле вершин и треугольников и на что уходит место."""
    views = scene.get("bufferViews", [])
    accessors = scene.get("accessors", [])

    def bytes_of(accessor):
        return views[accessor["bufferView"]]["byteLength"]

    images = sum(views[image["bufferView"]]["byteLength"] for image in scene.get("images", []) if "bufferView" in image)
    index_bytes = sum(bytes_of(a) for a in accessors if a["componentType"] in (5121, 5123, 5125))
    vertex_bytes = sum(bytes_of(a) for a in accessors if a["componentType"] == 5126)

    vertices, triangles, counted = 0, 0, set()
    for mesh in scene.get("meshes", []):
        for primitive in mesh["primitives"]:
            position = primitive["attributes"]["POSITION"]
            if position not in counted:  # куски одной части делят вершины: считаем их один раз
                counted.add(position)
                vertices += accessors[position]["count"]
            triangles += accessors[primitive["indices"]]["count"] // 3

    megabyte = 1024 * 1024
    print(f"Файл: {size / megabyte:.2f} МБ")
    print(f"  картинки {images / megabyte:.2f} МБ ({100 * images / size:.0f}%), вершины {vertex_bytes / 1024:.0f} КБ, "
          f"индексы {index_bytes / 1024:.0f} КБ, описание сцены {json_length / 1024:.0f} КБ")
    print(f"  частей {len(scene.get('meshes', []))}, материалов {len(scene.get('materials', []))}, "
          f"картинок {len(scene.get('images', []))}")
    print(f"  вершин {vertices}, треугольников {triangles}")
    return vertices, triangles


def blender_summary(path):
    """Импорт в Blender и подсчёт того, что получилось."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=path)

    vertices = triangles = loose = seams = 0
    print("Blender после импорта:")
    for obj in bpy.context.scene.objects:
        if obj.type != "MESH":
            continue
        mesh = obj.data
        work = bmesh.new()
        work.from_mesh(mesh)
        bmesh.ops.triangulate(work, faces=work.faces[:])
        part_triangles = len(work.faces)
        part_loose = sum(1 for vertex in work.verts if not vertex.link_faces)
        before = len(work.verts)
        bmesh.ops.remove_doubles(work, verts=work.verts[:], dist=1e-6)
        part_seams = before - len(work.verts)
        work.free()

        vertices += len(mesh.vertices)
        triangles += part_triangles
        loose += part_loose
        seams += part_seams
        print(f"  {obj.name[:44]:44} вершин {len(mesh.vertices):6}  треугольников {part_triangles:6}  "
              f"висящих {part_loose}  на швах {part_seams}  материалов {len(mesh.materials)}")
    print(f"  всего: вершин {vertices}, треугольников {triangles}, висящих {loose}, совпадающих на швах {seams}")
    for image in bpy.data.images:
        if image.size[0]:
            print(f"  картинка {image.name}: {image.size[0]}×{image.size[1]}, {image.colorspace_settings.name}")
    return vertices, triangles, loose


def main():
    arguments = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    if len(arguments) != 1:
        raise SystemExit("Нужен один аргумент: путь к файлу .glb")
    path = arguments[0]

    scene, size, json_length = read_glb(path)
    file_vertices, file_triangles = file_summary(scene, size, json_length)
    vertices, triangles, loose = blender_summary(path)

    same = (vertices, triangles) == (file_vertices, file_triangles)
    print("Итог: " + ("числа в файле и в Blender совпали" if same else
                      f"НЕ СОВПАЛО: в файле {file_vertices} вершин и {file_triangles} треугольников, "
                      f"в Blender {vertices} и {triangles}")
          + (f"; висящих вершин {loose}" if loose else "; висящих вершин нет"))
    sys.exit(0 if same and loose == 0 else 1)


main()
