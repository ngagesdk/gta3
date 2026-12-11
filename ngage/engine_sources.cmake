# engine_sources.cmake - engine files (src/liberty) built for the N-Gage in
# fixed point. Included by the top-level CMakeLists.txt (target gta3_engine).
#
# The whole engine converts now. Left out on purpose, because the N-Gage port
# replaces them or they are PC/Dreamcast only:
#   src/liberty/math/*        shadowed by src/ngage/math (gta3_fx)
#   skel/*                    platform layer: skel/ngage + crossplatform go into the game target
#   audio: OpenAL/Miles/EAX, sampman_dc, sampman_null   (sampman_ngage is the N-Gage backend)
#   CdStream (Windows), CdStreamDC/Posix (threads): CdStreamNgage reads synchronously
#   MBlur (Dreamcast): MBlur_ngage has no blur, Frontend_PS2, RwPS2AlphaTest
#   custompipes*, postfx, screendroplets, debugmenu
#   timebars                  float profiler overlay (TIMEBARS is off for the N-Gage)

set(GTA3_ENGINE_SOURCES
  # animation
  src/liberty/animation/AnimBlendAssocGroup.cpp
  src/liberty/animation/AnimBlendAssociation.cpp
  src/liberty/animation/AnimBlendClumpData.cpp
  src/liberty/animation/AnimBlendHierarchy.cpp
  src/liberty/animation/AnimBlendNode.cpp
  src/liberty/animation/AnimBlendSequence.cpp
  src/liberty/animation/AnimManager.cpp
  src/liberty/animation/Bones.cpp
  src/liberty/animation/CutsceneMgr.cpp
  src/liberty/animation/FrameUpdate.cpp
  src/liberty/animation/RpAnimBlend.cpp
  # audio
  src/liberty/audio/AudioCollision.cpp
  src/liberty/audio/AudioLogic.cpp
  src/liberty/audio/AudioManager.cpp
  src/liberty/audio/AudioScriptObject.cpp
  src/liberty/audio/DMAudio.cpp
  src/liberty/audio/MusicManager.cpp
  src/liberty/audio/PolRadio.cpp
  src/liberty/audio/sampman_ngage.cpp
  # buildings
  src/liberty/buildings/Building.cpp
  src/liberty/buildings/Treadable.cpp
  # collision
  src/liberty/collision/ColBox.cpp
  src/liberty/collision/ColLine.cpp
  src/liberty/collision/Collision.cpp
  src/liberty/collision/ColModel.cpp
  src/liberty/collision/ColPoint.cpp
  src/liberty/collision/ColSphere.cpp
  src/liberty/collision/ColTriangle.cpp
  src/liberty/collision/TempColModels.cpp
  src/liberty/collision/VuCollision.cpp
  # control
  src/liberty/control/AutoPilot.cpp
  src/liberty/control/Bridge.cpp
  src/liberty/control/CarAI.cpp
  src/liberty/control/CarCtrl.cpp
  src/liberty/control/Curves.cpp
  src/liberty/control/Darkel.cpp
  src/liberty/control/GameLogic.cpp
  src/liberty/control/Garages.cpp
  src/liberty/control/NameGrid.cpp
  src/liberty/control/OnscreenTimer.cpp
  src/liberty/control/PathFind.cpp
  src/liberty/control/Phones.cpp
  src/liberty/control/Pickups.cpp
  src/liberty/control/PowerPoints.cpp
  src/liberty/control/Record.cpp
  src/liberty/control/Remote.cpp
  src/liberty/control/Replay.cpp
  src/liberty/control/Restart.cpp
  src/liberty/control/RoadBlocks.cpp
  src/liberty/control/SceneEdit.cpp
  src/liberty/control/Script.cpp
  src/liberty/control/Script2.cpp
  src/liberty/control/Script3.cpp
  src/liberty/control/Script4.cpp
  src/liberty/control/Script5.cpp
  src/liberty/control/Script6.cpp
  src/liberty/control/ScriptDebug.cpp
  src/liberty/control/TrafficLights.cpp
  # core
  src/liberty/core/Accident.cpp
  src/liberty/core/AnimViewer.cpp
  src/liberty/core/Cam.cpp
  src/liberty/core/Camera.cpp
  src/liberty/core/CdStreamNgage.cpp
  src/liberty/core/Clock.cpp
  src/liberty/core/ControllerConfig.cpp
  src/liberty/core/Debug.cpp
  src/liberty/core/Directory.cpp
  src/liberty/core/EventList.cpp
  src/liberty/core/FileLoader.cpp
  src/liberty/core/FileMgr.cpp
  src/liberty/core/Fire.cpp
  src/liberty/core/Frontend.cpp
  src/liberty/core/FrontEndControls.cpp
  src/liberty/core/Game.cpp
  src/liberty/core/IniFile.cpp
  src/liberty/core/Lists.cpp
  src/liberty/core/main.cpp
  src/liberty/core/NgIsland.cpp
  src/liberty/core/NgPerf.cpp
  src/liberty/core/NgScreens.cpp
  src/liberty/core/NgFixedStep.cpp
  src/liberty/core/MenuScreens.cpp
  src/liberty/core/MenuScreensCustom.cpp
  src/liberty/core/obrstr.cpp
  src/liberty/core/Pad.cpp
  src/liberty/core/Placeable.cpp
  src/liberty/core/PlayerInfo.cpp
  src/liberty/core/Pools.cpp
  src/liberty/core/Profile.cpp
  src/liberty/core/Radar.cpp
  src/liberty/core/Range2D.cpp
  src/liberty/core/Range3D.cpp
  src/liberty/core/re3.cpp
  src/liberty/core/References.cpp
  src/liberty/core/Stats.cpp
  src/liberty/core/Streaming.cpp
  src/liberty/core/SurfaceTable.cpp
  src/liberty/core/Timer.cpp
  src/liberty/core/TimeStep.cpp
  src/liberty/core/User.cpp
  src/liberty/core/Wanted.cpp
  src/liberty/core/World.cpp
  src/liberty/core/ZoneCull.cpp
  src/liberty/core/Zones.cpp
  # entities
  src/liberty/entities/Dummy.cpp
  src/liberty/entities/Entity.cpp
  src/liberty/entities/Physical.cpp
  # extras
  src/liberty/extras/frontendoption.cpp
  # fakerw
  src/liberty/fakerw/fake.cpp
  # modelinfo
  src/liberty/modelinfo/BaseModelInfo.cpp
  src/liberty/modelinfo/ClumpModelInfo.cpp
  src/liberty/modelinfo/MloModelInfo.cpp
  src/liberty/modelinfo/ModelIndices.cpp
  src/liberty/modelinfo/ModelInfo.cpp
  src/liberty/modelinfo/PedModelInfo.cpp
  src/liberty/modelinfo/SimpleModelInfo.cpp
  src/liberty/modelinfo/TimeModelInfo.cpp
  src/liberty/modelinfo/VehicleModelInfo.cpp
  # objects
  src/liberty/objects/CutsceneHead.cpp
  src/liberty/objects/CutsceneObject.cpp
  src/liberty/objects/DummyObject.cpp
  src/liberty/objects/Object.cpp
  src/liberty/objects/ObjectData.cpp
  src/liberty/objects/ParticleObject.cpp
  src/liberty/objects/Projectile.cpp
  # peds
  src/liberty/peds/CivilianPed.cpp
  src/liberty/peds/CopPed.cpp
  src/liberty/peds/EmergencyPed.cpp
  src/liberty/peds/Gangs.cpp
  src/liberty/peds/Ped.cpp
  src/liberty/peds/PedAI.cpp
  src/liberty/peds/PedChat.cpp
  src/liberty/peds/PedDebug.cpp
  src/liberty/peds/PedFight.cpp
  src/liberty/peds/PedIK.cpp
  src/liberty/peds/PedPlacement.cpp
  src/liberty/peds/PedRoutes.cpp
  src/liberty/peds/PedType.cpp
  src/liberty/peds/PlayerPed.cpp
  src/liberty/peds/Population.cpp
  # renderer
  src/liberty/renderer/Antennas.cpp
  src/liberty/renderer/Clouds.cpp
  src/liberty/renderer/Console.cpp
  src/liberty/renderer/Coronas.cpp
  src/liberty/renderer/Credits.cpp
  src/liberty/renderer/Draw.cpp
  src/liberty/renderer/Fluff.cpp
  src/liberty/renderer/Font.cpp
  src/liberty/renderer/Glass.cpp
  src/liberty/renderer/Hud.cpp
  src/liberty/renderer/Instance.cpp
  src/liberty/renderer/Lines.cpp
  src/liberty/renderer/MBlur_ngage.cpp
  src/liberty/renderer/Particle.cpp
  src/liberty/renderer/ParticleMgr.cpp
  src/liberty/renderer/PlayerSkin.cpp
  src/liberty/renderer/PointLights.cpp
  src/liberty/renderer/RenderBuffer.cpp
  src/liberty/renderer/Renderer.cpp
  src/liberty/renderer/Rubbish.cpp
  src/liberty/renderer/Shadows.cpp
  src/liberty/renderer/Skidmarks.cpp
  src/liberty/renderer/SpecialFX.cpp
  src/liberty/renderer/Sprite.cpp
  src/liberty/renderer/Sprite2d.cpp
  src/liberty/renderer/TexList.cpp
  src/liberty/renderer/Timecycle.cpp
  src/liberty/renderer/WaterCannon.cpp
  src/liberty/renderer/WaterLevel.cpp
  src/liberty/renderer/Weather.cpp
  # rw
  src/liberty/rw/ClumpRead.cpp
  src/liberty/rw/Lights.cpp
  src/liberty/rw/MemoryHeap.cpp
  src/liberty/rw/MemoryMgr.cpp
  src/liberty/rw/NodeName.cpp
  src/liberty/rw/RwHelper.cpp
  src/liberty/rw/RwMatFX.cpp
  src/liberty/rw/TexRead.cpp
  src/liberty/rw/TexturePools.cpp
  src/liberty/rw/TxdStore.cpp
  src/liberty/rw/VisibilityPlugins.cpp
  # save
  src/liberty/save/Date.cpp
  src/liberty/save/GenericGameStorage.cpp
  src/liberty/save/MemoryCard.cpp
  src/liberty/save/PCSave.cpp
  # text
  src/liberty/text/Messages.cpp
  src/liberty/text/Pager.cpp
  src/liberty/text/Text.cpp
  # vehicles
  src/liberty/vehicles/Automobile.cpp
  src/liberty/vehicles/Boat.cpp
  src/liberty/vehicles/CarGen.cpp
  src/liberty/vehicles/Cranes.cpp
  src/liberty/vehicles/DamageManager.cpp
  src/liberty/vehicles/Door.cpp
  src/liberty/vehicles/Floater.cpp
  src/liberty/vehicles/HandlingMgr.cpp
  src/liberty/vehicles/Heli.cpp
  src/liberty/vehicles/Plane.cpp
  src/liberty/vehicles/Train.cpp
  src/liberty/vehicles/Transmission.cpp
  src/liberty/vehicles/Vehicle.cpp
  # weapons
  src/liberty/weapons/BulletInfo.cpp
  src/liberty/weapons/Explosion.cpp
  src/liberty/weapons/ProjectileInfo.cpp
  src/liberty/weapons/ShotInfo.cpp
  src/liberty/weapons/Weapon.cpp
  src/liberty/weapons/WeaponEffects.cpp
  src/liberty/weapons/WeaponInfo.cpp
)
