#define_option ssao_strength
#ifndef ssao_strength
#define ssao_strength 3.0
#endif


#import <./Engine/Shaders/Shared/Lights.glsl>
#import <./Engine/Shaders/Shared/PlayerInformation.glsl>
#import <./Engine/Shaders/Shared/PointShadow.frag>
#import <./Engine/Shaders/Shared/DirectionalShadow.frag>
#import <./Engine/Shaders/Shared/Material.frag>
#import <./Engine/Shaders/Shared/ColorSpace.glsl>

out vec4 finalColor;

in VS_FS {
    vec2 textureCoordinates;
} from_vs;

// G-Buffer inputs
uniform sampler2D pre_gNormalMap;      // World-space normal, packed
uniform sampler2D pre_gAlbedoSpecMap;  // Albedo (rgb), Material Index (a)
uniform sampler2D pre_gAmbientMap;     // Ambient Map (rgb)
uniform sampler2D pre_gSpecularMap;    // Specular Map (rgb)
uniform sampler2D pre_ssao;
uniform sampler2D pre_depthMap;

// Returns view-space position (w=1 after divide). Caller derives world pos and view-z from this.
vec4 ReconstructViewPos(vec2 texCoords, float depth) {
    vec4 clipSpacePosition = vec4(texCoords * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    vec4 viewSpacePosition = playerTransforms.inverseProjection * clipSpacePosition;
    return viewSpacePosition / viewSpacePosition.w;
}

vec3 unpackNormal(vec2 pa) {
    vec2 p = pa * 2.0 - 1.0;

    // Reconstruct Y-Up vector, appearently other up vectors require different formula
    vec3 n = vec3(p.x, 1.0 - abs(p.x) - abs(p.y), p.y);

    if (n.y < 0.0) {
        float oldX = n.x;
        n.x = (1.0 - abs(n.z)) * (oldX >= 0.0 ? 1.0 : -1.0);
        n.z = (1.0 - abs(oldX)) * (n.z >= 0.0 ? 1.0 : -1.0);
    }

    return normalize(n);
}

#import <./Engine/Shaders/Shared/Lighting.frag>

void main()
{
    //textureLod so the compiler can't merge these with the texture() reads after sumLights
    float depth = textureLod(pre_depthMap, from_vs.textureCoordinates, 0.0).r;
    vec4 viewSpacePos = ReconstructViewPos(from_vs.textureCoordinates, depth);
    float precise_view_z = abs(viewSpacePos.z);
    vec3 fragPos = (playerTransforms.inverseCamera * viewSpacePos).xyz;
    float viewDistance = length(viewSpacePos.xyz); // camera is at origin in view space

    vec3 normal = unpackNormal(texture(pre_gNormalMap, from_vs.textureCoordinates).xy);
    int materialIndex = int(textureLod(pre_gAlbedoSpecMap, from_vs.textureCoordinates, 0.0).a * 255.0 + 0.5);//8 bit round trip, truncating here lands us on the previous material
    float shininess = AllMaterialsArray.materials[materialIndex].shininess;

    vec3 directLighting;
    vec3 specularLighting;
    vec3 lightAmbient;
    sumLights(fragPos, normal, shininess, viewDistance, precise_view_z, directLighting, specularLighting, lightAmbient);

    vec3 albedo = texture(pre_gAlbedoSpecMap, from_vs.textureCoordinates).rgb;
    vec3 materialAmbient = AllMaterialsArray.materials[materialIndex].ambient;
    // If the material has an ambient map, it will be in the gAmbientMap
    if(materialHasMap(materialIndex, MATERIAL_AMBIENT_MAP)) {
        materialAmbient = texture(pre_gAmbientMap, from_vs.textureCoordinates).rgb;
    }
    vec3 materialSpecular = unpackUnorm4x8(AllMaterialsArray.materials[materialIndex].specularAndMaps).rgb;
    if(materialHasMap(materialIndex, MATERIAL_SPECULAR_MAP)) {
        materialSpecular = texture(pre_gSpecularMap, from_vs.textureCoordinates).rgb;
    }
    float ssao = texture(pre_ssao, from_vs.textureCoordinates).r;

    vec3 totalAmbient;
    vec3 fullyLitColor = combineLighting(directLighting, specularLighting, lightAmbient, albedo, materialSpecular, materialAmbient, totalAmbient);

    float occlusion = clamp(ssao * float(ssao_strength), 0.0, 1.0);
    vec3 occludedAmbient = totalAmbient * albedo * occlusion;//the lit color adds ambient times albedo, so that is what has to come off
    finalColor = vec4(linearToOutputColor(fullyLitColor - occludedAmbient), 1.0);
    gl_FragDepth = texture(pre_depthMap, from_vs.textureCoordinates).r;
}