# Makes the generated ground's and the lava's materials (Content/Materials/M_Terrain, M_Lava, M_Footprint, M_Glow), replacing them.
# Only some of them: set SHAMAN_MATERIALS=M_Glow first. Run (PowerShell):
# & "C:\Program Files\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "C:\Shaman UE5\Shaman.uproject" -EnablePlugins=PythonScriptPlugin -run=pythonscript "-script=C:/Shaman UE5/Tools/make_materials.py" -unattended -AllowCommandletRendering -nosplash
import os
import unreal

lib = unreal.MaterialEditingLibrary
FOLDER = "/Game/Materials"

def fresh(name):
    path = "%s/%s" % (FOLDER, name)
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        m = unreal.load_asset(path)
        lib.delete_all_material_expressions(m)
        return m
    return unreal.AssetToolsHelpers.get_asset_tools().create_asset(name, FOLDER, unreal.Material, unreal.MaterialFactoryNew())

def node(m, cls, x, y, **props):
    n = lib.create_material_expression(m, cls, x, y)
    for k, v in props.items():
        n.set_editor_property(k, v)
    return n

def custom(m, x, y, out, code, *inputs):
    n = node(m, unreal.MaterialExpressionCustom, x, y, code=code, output_type=out)
    pins = []
    for name, _, _ in inputs:
        p = unreal.CustomInput()
        p.set_editor_property("input_name", name)
        pins.append(p)
    n.set_editor_property("inputs", pins)
    for name, source, output in inputs:
        assert lib.connect_material_expressions(source, output, n, name), name
    return n

ONLY = [n for n in os.environ.get("SHAMAN_MATERIALS", "").split(",") if n]

def finish(m, name):
    if ONLY and name not in ONLY:
        return
    lib.recompile_material(m)
    ok = unreal.EditorAssetLibrary.save_loaded_asset(m, only_if_is_dirty=False)
    unreal.log_warning("MATERIAL %s saved %s" % (name, ok))

NOISE = """
struct F {
  float Hash(float3 p) { p = frac(p * 0.3183099 + 0.1); p *= 17.0; return frac(p.x * p.y * p.z * (p.x + p.y + p.z)); }
  float Noise(float3 x) {
    float3 i = floor(x), f = frac(x); f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(lerp(Hash(i), Hash(i + float3(1,0,0)), f.x), lerp(Hash(i + float3(0,1,0)), Hash(i + float3(1,1,0)), f.x), f.y),
                lerp(lerp(Hash(i + float3(0,0,1)), Hash(i + float3(1,0,1)), f.x), lerp(Hash(i + float3(0,1,1)), Hash(i + float3(1,1,1)), f.x), f.y), f.z);
  }
} N;
"""

# Ground: vertex colours; a thin darker line for every 100 uu of height (UV.x = height / 100), a stronger one every 500; grain.
m = fresh("M_Terrain")
color = node(m, unreal.MaterialExpressionVertexColor, -900, 0)
uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 200)
where = node(m, unreal.MaterialExpressionWorldPosition, -900, 350)
ground = custom(m, -450, 0, unreal.CustomMaterialOutputType.CMOT_FLOAT3, NOISE + """
float H = UV.x;
float W = max(fwidth(H), 1e-4);
float Minor = abs(frac(H - 0.5) - 0.5) / W;
float Major = abs(frac(H / 5.0 - 0.5) - 0.5) * 5.0 / W;
float Dry = saturate(H * 4.0);
float A = (1.0 - smoothstep(0.4, 1.5, Minor)) * saturate(1.4 - W * 5.0) * 0.20;
float B = (1.0 - smoothstep(0.7, 2.1, Major)) * saturate(1.4 - W) * 0.34;
float3 P = fmod(Pos, 100000.0);
float Grain = N.Noise(P / 90.0) * 0.6 + N.Noise(P / 23.0) * 0.4;
return Color * lerp(0.84, 1.14, Grain) * (1.0 - max(A, B) * Dry);
""", ("Color", color, ""), ("UV", uv, ""), ("Pos", where, ""))
lib.connect_material_property(ground, "", unreal.MaterialProperty.MP_BASE_COLOR)
rough = node(m, unreal.MaterialExpressionConstant, -450, 250, r=0.95)
lib.connect_material_property(rough, "", unreal.MaterialProperty.MP_ROUGHNESS)
spec = node(m, unreal.MaterialExpressionConstant, -450, 330, r=0.1)
lib.connect_material_property(spec, "", unreal.MaterialProperty.MP_SPECULAR)
finish(m, "M_Terrain")

# Lava: glows in the vertices' colour; bright veins and dark crust drift along the stream (UV.x along it, UV.y across). Vertex
# alpha = how hot it still is.
m = fresh("M_Lava")
m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
m.set_editor_property("two_sided", True)
color = node(m, unreal.MaterialExpressionVertexColor, -900, 0)
uv = node(m, unreal.MaterialExpressionTextureCoordinate, -900, 200)
time = node(m, unreal.MaterialExpressionTime, -900, 350)
lava = custom(m, -450, 0, unreal.CustomMaterialOutputType.CMOT_FLOAT3, NOISE + """
float Flow = T * lerp(0.02, 0.55, Heat);
float2 P = float2(UV.x * 2.2 - Flow * 2.0 * (1.15 - 0.6 * UV.y * UV.y), UV.y * 2.2);
float Warp = N.Noise(float3(P * 1.3, T * 0.15));
float Big = N.Noise(float3(P + Warp * 1.6, T * 0.2));
float Fine = N.Noise(float3(P * 3.1 + Warp * 2.0, T * 0.35));
float V = Big * 0.65 + Fine * 0.35;
float Vein = smoothstep(0.38, 0.72, V);
float3 Hot = Color * lerp(0.05, 1.0, Vein) + float3(1.0, 0.35, 0.03) * pow(Vein, 6.0) * 0.45;
float3 Cold = Color * lerp(0.7, 1.4, V);
return lerp(Cold, Hot, saturate(Heat)) * lerp(4.0, 1.9, saturate(Heat));
""", ("Color", color, ""), ("Heat", color, "A"), ("UV", uv, ""), ("T", time, ""))
lib.connect_material_property(lava, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
finish(m, "M_Lava")

# Footprint: a flat glow in the vertices' colour, as see-through as their alpha.
m = fresh("M_Footprint")
m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_TRANSLUCENT)
m.set_editor_property("two_sided", True)
color = node(m, unreal.MaterialExpressionVertexColor, -600, 0)
glow = custom(m, -300, 0, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "return Color * 1.6;", ("Color", color, ""))
lib.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
lib.connect_material_property(color, "A", unreal.MaterialProperty.MP_OPACITY)
finish(m, "M_Footprint")

# Glow: light in the vertices' colour, added to what is behind it; alpha is how bright.
m = fresh("M_Glow")
m.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
m.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
m.set_editor_property("two_sided", True)
color = node(m, unreal.MaterialExpressionVertexColor, -600, 0)
glow = custom(m, -300, 0, unreal.CustomMaterialOutputType.CMOT_FLOAT3, "return Color * A * A * 14.0;", ("Color", color, ""), ("A", color, "A"))
lib.connect_material_property(glow, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
finish(m, "M_Glow")
