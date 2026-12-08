# Install Studio's material inspection hooks into its private shader tree.
file(COPY "${donor}/" DESTINATION "${output}" PATTERN "objectHF.hlsli" EXCLUDE)
file(COPY "${CMAKE_CURRENT_LIST_DIR}/shaders/studio_modes.h" DESTINATION "${output}")
file(READ "${donor}/objectHF.hlsli" shader)
function(insert_before anchor code)
    string(FIND "${shader}" "${anchor}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "Review Studio material inspection hook in ${donor}/objectHF.hlsli: ${anchor}")
    endif()
    string(REPLACE "${anchor}" "${code}\n${anchor}" shader "${shader}")
    set(shader "${shader}" PARENT_SCOPE)
endfunction()
insert_before("surface.create(material, surface.baseColor, surfaceMap, specularMap);" [=[
    if (material.userdata.x == STUDIO_MATERIAL_OVERRIDE && material.userdata.y == STUDIO_DETAIL_LIGHTING)
        surface.baseColor.rgb = 0.5h;
]=])
insert_before("half4 color = surface.baseColor;" [=[
#ifdef TILEDFORWARD
    // Keep the textured color and authored occlusion before lighting and screen-space AO.
    const half3 studioBaseColor = surface.baseColor.rgb;
    const half studioMaterialAO = saturate(surface.occlusion);
#endif
]=])
insert_before("color = saturateMediump(color);" [=[
#ifdef TILEDFORWARD
    if (material.userdata.x == STUDIO_MATERIAL_OVERRIDE && material.userdata.y == STUDIO_SHADED_UNLIT)
    {
        const float facing = saturate(dot(surface.N, surface.V));
        const float fresnel = lerp(0.206, 1.0, pow(1.0 - facing, 1.155));
        const float3 base = saturate(2.2 * pow(max(float3(studioBaseColor), 0.0), 0.7));
        const float3 preview = base * (0.5 * fresnel * studioMaterialAO * studioMaterialAO);
        // A black inspection result falls back to the normally rendered pixel (e.g. emissive).
        if (any(preview > 0.0))
            color.rgb = preview;
    }
#endif
]=])
file(CONFIGURE OUTPUT "${output}/objectHF.hlsli" CONTENT "#include \"studio_modes.h\"\n${shader}" @ONLY)
