# Перевод нашего .glb в .fbx для Unity через Blender.
#
# Запуск (Blender без окна):
#   /Applications/Blender.app/Contents/MacOS/Blender --background --python tools/glb_to_fbx.py -- build/export/TriStone.glb build/export/unity/TriStone
#
# Что получается в папке выхода:
#   TriStone.fbx      геометрия, узлы и материалы; текстуры в файл не вшиты
#   Textures/*.png           картинки цвета и свечения, на которые ссылаются материалы
#   Textures/Normals/*.png   карты нормалей — отдельной папкой, чтобы Unity мог пометить их при импорте
#   Textures/Terrain/*.png   слои земли для плавного смешивания (только у земли из exportground_dev)
#   Textures/Blend/*.png     вторые текстуры смешивания по вершинам (шейдеры *_vertblend*)
#                            (в проекте Unity это делает Assets/Converted/Editor/Ds2ImportSettings.cs)
#   TriStone.materials.json  то, что FBX о материалах не доносит: вырез по альфе и его порог, двусторонность,
#                            прозрачность и цвет (вода), гладкость, свечение (лава), слои земли, вторая
#                            текстура смешивания (её ставит Assets/Converted/Editor/Ds2VertexBlendMaterials.cs)
#                            (в проекте Unity слои земли ставит Assets/Converted/Editor/Ds2TerrainMaterials.cs)
#                            (в проекте Unity это читает Assets/Converted/Editor/Ds2MaterialSettings.cs)
#
# Что делает скрипт:
#   масштаб   — единица игры это сантиметр (ящик 87, бочка 78×83), Unity считает в метрах: всё уменьшается в 100 раз;
#   оси       — вверх Y, вперёд −Z, как ждёт Unity; поворот запекается в вершины, чтобы у объектов не было −90°;
#   повторы   — меш, который стоит в сцене много раз, остаётся в файле один (в Blender это связанные копии);
#   текстуры  — сохраняются файлами PNG один раз, одинаковые имена получают номер.
import json
import os
import struct
import sys

import bpy

SCALE = 0.01  # сантиметры игры → метры Unity


def arguments():
    rest = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    if len(rest) < 2:
        sys.exit("нужно: вход.glb папка_выхода")
    return rest[0], rest[1]


def unmix_vertex_colors():
    """Картинку цвета — прямо в материал, мимо умножения на цвет вершин.

    Когда у куска есть COLOR_0 (смешивание по вершинам), импорт glTF ставит между картинкой и Base Color узел
    MIX × цвет вершины, и экспорт FBX теряет картинку. Цвет вершин остаётся в меше — им пользуется шейдер
    в Unity (DS2/VertexBlend), а в материал FBX идёт сама картинка.
    """
    for material in bpy.data.materials:
        if not material.use_nodes:
            continue
        tree = material.node_tree
        bsdf = next((n for n in tree.nodes if n.type == 'BSDF_PRINCIPLED'), None)
        if bsdf is None or not bsdf.inputs['Base Color'].links:
            continue
        mix = bsdf.inputs['Base Color'].links[0].from_node
        if mix.type != 'MIX':
            continue
        image = next((link.from_node for socket in mix.inputs for link in socket.links if link.from_node.type == 'TEX_IMAGE'), None)
        if image is not None:
            tree.links.new(image.outputs['Color'], bsdf.inputs['Base Color'])


def save_textures(folder):
    """Картинки из .glb лежат внутри него; Unity нужны файлы. Возвращает число сохранённых."""
    normals = os.path.join(folder, "Normals")
    os.makedirs(normals, exist_ok=True)
    used = set()
    saved = 0
    for image in bpy.data.images:
        if image.size[0] == 0 or image.users == 0:
            continue
        base = bpy.path.clean_name(os.path.splitext(image.name)[0]) or "texture"
        name, number = base, 1
        while name.lower() in used:
            number += 1
            name = f"{base}_{number}"
        used.add(name.lower())
        # карту нормалей Blender при импорте .glb помечает как «не цвет»
        is_normal = image.colorspace_settings.name == 'Non-Color'
        path = os.path.join(normals if is_normal else folder, name + ".png")
        if image.packed_file:  # байты PNG из .glb пишутся как есть, без перекодирования
            with open(path, "wb") as out:
                out.write(image.packed_file.data)
            image.unpack(method='REMOVE')
        else:
            image.file_format = 'PNG'
            image.save(filepath=path)
        image.filepath = path
        image.name = name
        saved += 1
    return saved


def alpha_cutoff(material):
    """Порог выреза по альфе или None, если материал сплошной.

    Вырез (alphaMode MASK в .glb) Blender собирает узлами: альфа = 1 − (альфа текстуры < порог).
    До версии 4.2 вместо узлов стоял режим CLIP с порогом в самом материале.
    """
    if material.blend_method == 'CLIP':
        return material.alpha_threshold
    if not material.node_tree:
        return None
    for node in material.node_tree.nodes:
        if node.type != 'BSDF_PRINCIPLED' or not node.inputs['Alpha'].is_linked:
            continue
        source = node.inputs['Alpha'].links[0].from_node
        if source.type != 'MATH' or source.operation != 'SUBTRACT' or not source.inputs[1].is_linked:
            return None
        compare = source.inputs[1].links[0].from_node
        if compare.type == 'MATH' and compare.operation == 'LESS_THAN':
            return compare.inputs[1].default_value
    return None


def principled(material):
    """Узел Principled BSDF материала или None (у материала без узлов его нет)."""
    if not material.node_tree:
        return None
    for node in material.node_tree.nodes:
        if node.type == 'BSDF_PRINCIPLED':
            return node
    return None


def describe(material):
    """Одна запись описания материалов: то, что FBX до Unity не доносит или доносит ненадёжно.

    вырез        alphaMode MASK в .glb            листва, трава
    прозрачность alphaMode BLEND и baseColorFactor вода: цвет (0.117 0.119 0.122) и непрозрачность 0.9
    гладкость    1 − roughnessFactor              вода 0.95, всё остальное 0.2
    свечение     emissiveTexture                  лава (её же картинка), руны, светящиеся камни
    """
    cutoff = alpha_cutoff(material)
    entry = {
        "name": material.name,
        "alphaClip": cutoff is not None,
        "cutoff": round(cutoff, 4) if cutoff is not None else 0.0,
        "doubleSided": not material.use_backface_culling,
        "transparent": material.surface_render_method == 'BLENDED',
        "color": [1.0, 1.0, 1.0, 1.0],
        "smoothness": 0.2,
        "emissive": False,
    }
    node = principled(material)
    if node:
        color, alpha = node.inputs['Base Color'], node.inputs['Alpha']
        if not color.is_linked:
            entry["color"][:3] = [round(c, 4) for c in color.default_value[:3]]
        if not alpha.is_linked:
            entry["color"][3] = round(alpha.default_value, 4)
        entry["smoothness"] = round(1.0 - node.inputs['Roughness'].default_value, 4)
        entry["emissive"] = node.inputs['Emission Color'].is_linked and node.inputs['Emission Strength'].default_value > 0
    return entry


def material_extras(source, folder):
    """То, что экспорт пишет в extras материалов и чего Blender не читает: материал → поля для materials.json.

    Слои земли для плавного смешивания (writeBlendedGround):
      extras {"ds2TerrainLayers": [{"texture": 3, "scale": 200}, ...]}
      → "terrainLayers": [{"texture": "Textures/Terrain/Z1_grass_diff.png", "tiling": 0.5}, ...]
      scale — единиц мира (сантиметров) на один повтор, отсюда повторов на метр = 100 / scale.
    Вторая текстура смешивания по вершинам (material/vertex_blend.hpp):
      extras {"ds2VertexBlend": {"texture": 5, "normal": 6}}        (номер −1 — нет)
      → "vertexBlend": {"texture": "Textures/Blend/Z1_CliffRocks_Tiling_Diff.png", "normal": "Textures/Blend/....png"}
    Blender берёт из .glb только картинки, на которые ссылается сам материал, поэтому эти картинки достаются
    из .glb здесь и кладутся в Textures/Terrain и Textures/Blend как есть.
    """
    with open(source, "rb") as f:
        data = f.read()
    json_length = struct.unpack_from("<I", data, 12)[0]
    gltf = json.loads(data[20:20 + json_length])
    binary = 20 + json_length + 8
    written = {}

    def picture(texture, subfolder):
        if texture < 0:
            return ""
        image = gltf["textures"][texture]["source"]
        key = (image, subfolder)
        if key not in written:
            view = gltf["bufferViews"][gltf["images"][image]["bufferView"]]
            start = binary + view.get("byteOffset", 0)
            name = bpy.path.clean_name(gltf["images"][image].get("name", f"image_{image}")) + ".png"
            out_folder = os.path.join(folder, "Textures", subfolder)
            os.makedirs(out_folder, exist_ok=True)
            with open(os.path.join(out_folder, name), "wb") as out:
                out.write(data[start:start + view["byteLength"]])
            written[key] = f"Textures/{subfolder}/{name}"
        return written[key]

    extras = {}
    for material in gltf.get("materials", []):
        found = material.get("extras", {})
        fields = {}
        if "ds2TerrainLayers" in found:
            fields["terrainLayers"] = [{"texture": picture(layer["texture"], "Terrain"),
                                        "tiling": round(100.0 / layer["scale"], 5)} for layer in found["ds2TerrainLayers"]]
        if "ds2VertexBlend" in found:
            blend = found["ds2VertexBlend"]
            fields["vertexBlend"] = {"texture": picture(blend["texture"], "Blend"),
                                     "normal": picture(blend["normal"], "Blend")}
        if fields:
            extras[material["name"]] = fields
    return extras


def write_materials(path, extras):
    """Пишет описание материалов рядом с FBX (extras — из material_extras). Возвращает число материалов с вырезом."""
    materials = []
    for material in bpy.data.materials:
        if not material.users:
            continue
        entry = describe(material)
        entry.update(extras.get(material.name, {}))
        materials.append(entry)
    with open(path, "w", encoding="utf-8") as out:
        json.dump({"materials": materials}, out, ensure_ascii=False, indent=1)
        out.write("\n")
    return sum(1 for m in materials if m["alphaClip"])


def main():
    source, folder = arguments()
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=source)
    unmix_vertex_colors()

    textures = save_textures(os.path.join(folder, "Textures"))
    name = os.path.splitext(os.path.basename(source))[0]
    target = os.path.join(folder, name + ".fbx")
    cutouts = write_materials(os.path.join(folder, name + ".materials.json"), material_extras(source, folder))
    bpy.ops.export_scene.fbx(
        filepath=target,
        object_types={'MESH', 'EMPTY'},
        global_scale=SCALE,
        apply_unit_scale=True,
        apply_scale_options='FBX_SCALE_ALL',
        axis_forward='-Z',
        axis_up='Y',
        bake_space_transform=True,
        use_mesh_modifiers=False,  # иначе связанные копии превратятся в отдельные меши
        mesh_smooth_type='OFF',    # нормали берутся наши, из файла
        use_tspace=False,          # касательные Unity посчитает сам при импорте
        path_mode='RELATIVE',
        embed_textures=False,
        bake_anim=False,
        add_leaf_bones=False,
        colors_type='LINEAR',      # цвет вершин: веса слоёв земли и доля текстуры смешивания — без перевода в sRGB
    )

    meshes = [o for o in bpy.data.objects if o.type == 'MESH']
    print(f"FBX: {target}")
    print(f"  объектов {len(meshes)}, мешей {len({o.data.name for o in meshes})}, "
          f"материалов {len([m for m in bpy.data.materials if m.users])} (с вырезом {cutouts}), текстур {textures}, "
          f"файл {os.path.getsize(target) / 1048576:.1f} МБ")


main()
