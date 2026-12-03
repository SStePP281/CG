#ifndef PPS_SCENE_TEXTURES_HLSL
#define PPS_SCENE_TEXTURES_HLSL

Texture2D gSceneAlbedo  : register(t1);
Texture2D gSceneNormal  : register(t2);
Texture2D gSceneMatData : register(t3);
Texture2D gSceneDepth   : register(t4);

#endif
