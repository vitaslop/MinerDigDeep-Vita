// Generated from vita/tools/convert/raw_game.py (PS_LAYOUT / RENDERER_PREFIX); do not edit by hand.
static const char kPsLayout[] = R"LAYOUT(
m_GameObject P
lengthInSec f
simulationSpeed f
stopAction i
cullingMode i
ringBufferMode i
ringBufferLoopRange V2
looping b
prewarm b
playOnAwake b
useUnscaledTime b
autoRandomSeed b
useRigidbodyForVelocity b A
startDelay MMC
moveWithTransform i
moveWithCustomTransform P
scalingMode i
randomSeed i
InitialModule {
enabled b A

startLifetime MMC
startSpeed MMC
startColor MMG
startSize MMC
startSizeY MMC
startSizeZ MMC
startRotationX MMC
startRotationY MMC
startRotation MMC
randomizeRotationDirection f
maxNumParticles i
size3D b
rotation3D b A
gravityModifier MMC
}
ShapeModule {
enabled b A

type i
angle f
length f
boxThickness V3
radiusThickness f
donutRadius f
m_Position V3
m_Rotation V3
m_Scale V3
placementMode i
m_MeshMaterialIndex i
m_MeshNormalOffset f
m_MeshSpawn {
mode i
spread f
speed MMC
}
m_Mesh P
m_MeshRenderer P
m_SkinnedMeshRenderer P
m_Sprite P
m_SpriteRenderer P
m_UseMeshMaterialIndex b
m_UseMeshColors b
alignToDirection b A
m_Texture P
m_TextureClipChannel i
m_TextureClipThreshold f
m_TextureUVChannel i
m_TextureColorAffectsParticles b
m_TextureAlphaAffectsParticles b
m_TextureBilinearFiltering b A
randomDirectionAmount f
sphericalDirectionAmount f
randomPositionAmount f
radius {
value f
mode i
spread f
speed MMC
}
arc {
value f
mode i
spread f
speed MMC
}
}
EmissionModule {
enabled b A

rateOverTime MMC
rateOverDistance MMC
m_BurstCount i
m_Bursts [
time f
countCurve MMC
cycleCount i
repeatInterval f
probability f
]
}
SizeModule {
enabled b A

curve MMC
y MMC
z MMC
separateAxes b A
}
RotationModule {
enabled b A

x MMC
y MMC
curve MMC
separateAxes b A
}
ColorModule {
enabled b A

gradient MMG
}
UVModule {
enabled b A

mode i
timeMode i
fps f
frameOverTime MMC
startFrame MMC
speedRange V2
tilesX i
tilesY i
animationType i
rowIndex i
cycles f
uvChannelMask i
rowMode i
sprites [
sprite P
]
flipU f
flipV f
}
VelocityModule {
enabled b A

x MMC
y MMC
z MMC
orbitalX MMC
orbitalY MMC
orbitalZ MMC
orbitalOffsetX MMC
orbitalOffsetY MMC
orbitalOffsetZ MMC
radial MMC
speedModifier MMC
inWorldSpace b A
}
InheritVelocityModule {
enabled b A

m_Mode i
m_Curve MMC
}
ForceModule {
enabled b A

x MMC
y MMC
z MMC
inWorldSpace b
randomizePerFrame b A
}
ExternalForcesModule {
enabled b A

multiplierCurve MMC
influenceFilter i
influenceMask {
m_Bits u
}
influenceList [
item P
]
}
ClampVelocityModule {
enabled b A

x MMC
y MMC
z MMC
magnitude MMC
separateAxis b
inWorldSpace b
multiplyDragByParticleSize b
multiplyDragByParticleVelocity b A
dampen f
drag MMC
}
NoiseModule {
enabled b A

strength MMC
strengthY MMC
strengthZ MMC
separateAxes b A
frequency f
damping b A
octaves i
octaveMultiplier f
octaveScale f
quality i
scrollSpeed MMC
remap MMC
remapY MMC
remapZ MMC
remapEnabled b A
positionAmount MMC
rotationAmount MMC
sizeAmount MMC
}
SizeBySpeedModule {
enabled b A

curve MMC
y MMC
z MMC
range V2
separateAxes b A
}
RotationBySpeedModule {
enabled b A

x MMC
y MMC
curve MMC
separateAxes b A
range V2
}
ColorBySpeedModule {
enabled b A

gradient MMG
range V2
}
CollisionModule {
enabled b A

type i
collisionMode i
colliderForce f
multiplyColliderForceByParticleSize b
multiplyColliderForceByParticleSpeed b
multiplyColliderForceByCollisionAngle b A
plane0 P
plane1 P
plane2 P
plane3 P
plane4 P
plane5 P
m_Dampen MMC
m_Bounce MMC
m_EnergyLossOnCollision MMC
minKillSpeed f
maxKillSpeed f
radiusScale f
collidesWith {
m_Bits u
}
maxCollisionShapes i
quality i
voxelSize f
collisionMessages b
collidesWithDynamic b
interiorCollisions b A
}
TriggerModule {
enabled b A

collisionShape0 P
collisionShape1 P
collisionShape2 P
collisionShape3 P
collisionShape4 P
collisionShape5 P
inside i
outside i
enter i
exit i
radiusScale f
}
SubModule {
enabled b A

subEmitters [
emitter P
type i
properties i
emitProbability f
]
}
LightsModule {
enabled b A

ratio f
light P
randomDistribution b
color b
range b
intensity b A
rangeCurve MMC
intensityCurve MMC
maxLights i
}
TrailModule {
enabled b A

mode i
ratio f
lifetime MMC
minVertexDistance f
textureMode i
ribbonCount i
shadowBias f
worldSpace b
dieWithParticles b
sizeAffectsWidth b
sizeAffectsLifetime b
inheritParticleColor b
generateLightingData b
splitSubEmitterRibbons b
attachRibbonsToTransform b A
colorOverLifetime MMG
widthOverTrail MMC
colorOverTrail MMG
}
CustomDataModule {
enabled b A

mode0 i
vectorComponentCount0 i
color0 MMG
vector0_0 MMC
vector0_1 MMC
vector0_2 MMC
vector0_3 MMC
mode1 i
vectorComponentCount1 i
color1 MMG
vector1_0 MMC
vector1_1 MMC
vector1_2 MMC
vector1_3 MMC
}
)LAYOUT";
static const char kRendererPrefix[] = R"LAYOUT(
m_GameObject P
m_Enabled b
m_CastShadows b
m_ReceiveShadows b
m_DynamicOccludee b
m_MotionVectors b
m_LightProbeUsage b
m_ReflectionProbeUsage b
m_RayTracingMode b A
m_RenderingLayerMask u
m_RendererPriority i
m_LightmapIndex H2
m_LightmapTilingOffset V4
m_LightmapTilingOffsetDynamic V4
m_Materials [
item P
]
m_StaticBatchInfo H2
m_StaticBatchRoot P
m_ProbeAnchor P
m_LightProbeVolumeOverride P
m_SortingLayerID i
m_SortingLayer h
m_SortingOrder h A
)LAYOUT";
