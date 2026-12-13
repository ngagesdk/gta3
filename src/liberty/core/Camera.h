#pragma once
#include "Placeable.h"

class CEntity;
class CPed;
class CAutomobile;
class CGarage;

extern int16 DebugCamMode;

enum
{
	NUMBER_OF_VECTORS_FOR_AVERAGE = 2,
	MAX_NUM_OF_SPLINETYPES = 4,
#ifdef GTA_NGAGE
	MAX_NUM_OF_NODES = 64	// for trains: train.dat has 25, train2.dat 38 (800 x 56 bytes was 45 KB of static RAM)
#else
	MAX_NUM_OF_NODES = 800	// for trains
#endif
};

#define DEFAULT_NEAR (0.9f)
enum
{
	CAM_ZOOM_1STPRS,
	CAM_ZOOM_1,
	CAM_ZOOM_2,
	CAM_ZOOM_3,
	CAM_ZOOM_TOPDOWN,
	CAM_ZOOM_CINEMATIC,
};

#ifdef FREE_CAM // LCS values
#define FREE_CAR_ZOOM_VALUE_1 (-1.0f)
#define FREE_CAR_ZOOM_VALUE_2 (2.0f)
#define FREE_CAR_ZOOM_VALUE_3 (6.0f)

#define FREE_BOAT_ZOOM_VALUE_1 (-2.41f)
#define FREE_BOAT_ZOOM_VALUE_2 (6.49f)
#define FREE_BOAT_ZOOM_VALUE_3 (15.0f)
#endif

#define DEFAULT_CAR_ZOOM_VALUE_1 (0.05f)
#define DEFAULT_CAR_ZOOM_VALUE_2 (1.9f)
#define DEFAULT_CAR_ZOOM_VALUE_3 (3.9f)

const Real DefaultFOV = 70.0f; // beta: 80.0f

class CCam
{
public:
	enum
	{
		MODE_NONE = 0,
		MODE_TOPDOWN,
		MODE_GTACLASSIC,
		MODE_BEHINDCAR,
		MODE_FOLLOWPED,
		MODE_AIMING,
		MODE_DEBUG,
		MODE_SNIPER,
		MODE_ROCKETLAUNCHER,
		MODE_MODELVIEW,
		MODE_BILL,
		MODE_SYPHON,
		MODE_CIRCLE,
		MODE_CHEESYZOOM,
		MODE_WHEELCAM,
		MODE_FIXED,
		MODE_1STPERSON,
		MODE_FLYBY,
		MODE_CAM_ON_A_STRING,
		MODE_REACTION,
		MODE_FOLLOW_PED_WITH_BIND,
		MODE_CHRIS,
		MODE_BEHINDBOAT,
		MODE_PLAYER_FALLEN_WATER,
		MODE_CAM_ON_TRAIN_ROOF,
		MODE_CAM_RUNNING_SIDE_TRAIN,
		MODE_BLOOD_ON_THE_TRACKS,
		MODE_IM_THE_PASSENGER_WOOWOO,
		MODE_SYPHON_CRIM_IN_FRONT,
		MODE_PED_DEAD_BABY,
		MODE_PILLOWS_PAPS,
		MODE_LOOK_AT_CARS,
		MODE_ARRESTCAM_ONE,
		MODE_ARRESTCAM_TWO,
		MODE_M16_1STPERSON,
		MODE_SPECIAL_FIXED_FOR_SYPHON,
		MODE_FIGHT_CAM,
		MODE_TOP_DOWN_PED,
		MODE_SNIPER_RUNABOUT,
		MODE_ROCKETLAUNCHER_RUNABOUT,
		MODE_1STPERSON_RUNABOUT,
		MODE_M16_1STPERSON_RUNABOUT,
		MODE_FIGHT_CAM_RUNABOUT,
		MODE_EDITOR,
		MODE_HELICANNON_1STPERSON, // vice city leftover
	};

	bool    bBelowMinDist; //used for follow ped mode
	bool    bBehindPlayerDesired; //used for follow ped mode
	bool    m_bCamLookingAtVector;
	bool    m_bCollisionChecksOn;
	bool    m_bFixingBeta; //used for camera on a string
	bool    m_bTheHeightFixerVehicleIsATrain;
	bool    LookBehindCamWasInFront;
	bool    LookingBehind;
	bool    LookingLeft;
	bool    LookingRight;
	bool    ResetStatics; //for interpolation type stuff to work
	bool    Rotating;

	int16   Mode;                   // CameraMode
	uint32  m_uiFinishTime;

	int     m_iDoCollisionChecksOnFrameNum; 
	int     m_iDoCollisionCheckEveryNumOfFrames;
	int     m_iFrameNumWereAt;
	int     m_iRunningVectorArrayPos;
	int     m_iRunningVectorCounter;
	int     DirectionWasLooking;

	Real   f_max_role_angle; //=DEGTORAD(5.0f);    
	Real   f_Roll; //used for adding a slight roll to the camera in the
	Real	f_rollSpeed;
	Real   m_fSyphonModeTargetZOffSet;
	Real	m_fRoadOffSet;
	Real   m_fAmountFractionObscured;
	Real   m_fAlphaSpeedOverOneFrame;
	Real   m_fBetaSpeedOverOneFrame;
	Real   m_fBufferedTargetBeta;
	Real   m_fBufferedTargetOrientation;
	Real   m_fBufferedTargetOrientationSpeed;
	Real   m_fCamBufferedHeight;
	Real   m_fCamBufferedHeightSpeed;
	Real   m_fCloseInPedHeightOffset;
	Real   m_fCloseInPedHeightOffsetSpeed;
	Real   m_fCloseInCarHeightOffset;
	Real   m_fCloseInCarHeightOffsetSpeed;
	Real   m_fDimensionOfHighestNearCar;       
	Real   m_fDistanceBeforeChanges;
	Real   m_fFovSpeedOverOneFrame;
	Real   m_fMinDistAwayFromCamWhenInterPolating;
	Real   m_fPedBetweenCameraHeightOffset;
	Real   m_fPlayerInFrontSyphonAngleOffSet;
	Real   m_fRadiusForDead;
	Real   m_fRealGroundDist; //used for follow ped mode
	Real   m_fTargetBeta;
	RealAccum m_fTimeElapsedFloat;	// ms since the fly-by started (a Real would wrap after 32.7 s)  
  
	Real   m_fTransitionBeta;
	Real   m_fTrueBeta;
	Real   m_fTrueAlpha;
	Real   m_fInitialPlayerOrientation; //used for first person

	Real   Alpha;
	Real   AlphaSpeed;
	Real   FOV;
	Real   FOVSpeed;
	Real   Beta;
	Real   BetaSpeed;
	Real   Distance;
	Real   DistanceSpeed;
	Real   CA_MIN_DISTANCE;
	Real   CA_MAX_DISTANCE;
	Real   SpeedVar;

	CVector m_cvecSourceSpeedOverOneFrame;
	CVector m_cvecTargetSpeedOverOneFrame;
	CVector m_cvecUpOverOneFrame;

	CVector m_cvecTargetCoorsForFudgeInter;
	CVector m_cvecCamFixedModeVector;
	CVector m_cvecCamFixedModeSource;
	CVector m_cvecCamFixedModeUpOffSet;
	CVector m_vecLastAboveWaterCamPosition;  //helper for when the player has gone under the water
	CVector m_vecBufferedPlayerBodyOffset;

	// The three vectors that determine this camera for this frame
	CVector Front;                                                  // Direction of looking in
	CVector Source;                                                 // Coors in world space
	CVector SourceBeforeLookBehind;
	CVector Up;                                                     // Just that
	CVector m_arrPreviousVectors[NUMBER_OF_VECTORS_FOR_AVERAGE];    // used to average stuff
	CEntity *CamTargetEntity;

	Real       m_fCameraDistance;
	Real       m_fIdealAlpha;
	Real       m_fPlayerVelocity;
	CAutomobile  *m_pLastCarEntered; // So interpolation works
	CPed         *m_pLastPedLookedAt;// So interpolation works 
	bool        m_bFirstPersonRunAboutActive;

	CCam(void) { Init(); }
	void Init(void);
	void Process(void);
	void ProcessSpecialHeightRoutines(void);
	void GetVectorsReadyForRW(void);
	CVector DoAverageOnVector(const CVector &vec);
	Real GetPedBetaAngleForClearView(const CVector &Target, Real Dist, Real BetaOffset, bool checkBuildings, bool checkVehicles, bool checkPeds, bool checkObjects, bool checkDummies);
	void WorkOutCamHeightWeeCar(CVector &TargetCoors, Real TargetOrientation);
	void WorkOutCamHeight(const CVector &TargetCoors, Real TargetOrientation, Real TargetHeight);
	bool RotCamIfInFrontCar(CVector &TargetCoors, Real TargetOrientation);
	bool FixCamIfObscured(CVector &TargetCoors, Real TargetHeight, Real TargetOrientation);
	void Cam_On_A_String_Unobscured(const CVector &TargetCoors, Real BaseDist);
	void FixCamWhenObscuredByVehicle(const CVector &TargetCoors);
	void LookBehind(void);
	void LookLeft(void);
	void LookRight(void);
	void ClipIfPedInFrontOfPlayer(void);
	void KeepTrackOfTheSpeed(const CVector &source, const CVector &target, const CVector &up, const Real &alpha, const Real &beta, const Real &fov);
	bool Using3rdPersonMouseCam(void);
	bool GetWeaponFirstPersonOn(void);
	bool IsTargetInWater(const CVector &CamCoors);
	void AvoidWallsTopDownPed(const CVector &TargetCoors, const CVector &Offset, Real *Adjuster, Real *AdjusterSpeed, Real yDistLimit);
	void PrintMode(void);

	void Process_Debug(const CVector&, Real, Real, Real);
#ifdef GTA_SCENE_EDIT
	void Process_Editor(const CVector&, Real, Real, Real);
#endif
	void Process_ModelView(const CVector &CameraTarget, Real, Real, Real);
	void Process_FollowPed(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_FollowPedWithMouse(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_BehindCar(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_Cam_On_A_String(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_TopDown(const CVector &CameraTarget, Real TargetOrientation, Real SpeedVar, Real TargetSpeedVar);
	void Process_TopDownPed(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_Rocket(const CVector &CameraTarget, Real, Real, Real);
	void Process_M16_1stPerson(const CVector &CameraTarget, Real, Real, Real);
	void Process_1stPerson(const CVector &CameraTarget, Real, Real, Real);
	void Process_1rstPersonPedOnPC(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_Sniper(const CVector &CameraTarget, Real, Real, Real);
	void Process_Syphon(const CVector &CameraTarget, Real, Real, Real);
	void Process_Syphon_Crim_In_Front(const CVector &CameraTarget, Real, Real, Real);
	void Process_BehindBoat(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_Fight_Cam(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_FlyBy(const CVector&, Real, Real, Real);
	void Process_WheelCam(const CVector&, Real, Real, Real);
	void Process_Fixed(const CVector &CameraTarget, Real, Real, Real);
	void Process_Player_Fallen_Water(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_Circle(const CVector &CameraTarget, Real, Real, Real);
	void Process_SpecialFixedForSyphon(const CVector &CameraTarget, Real, Real, Real);
	void ProcessPedsDeadBaby(void);
	bool ProcessArrestCamOne(void);
	bool ProcessArrestCamTwo(void);

	/* Some of the unused PS2 cams */
	void Process_Chris_With_Binding_PlusRotation(const CVector &CameraTarget, Real, Real, Real);
	void Process_ReactionCam(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_FollowPed_WithBinding(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	// TODO:
	// CCam::Process_CushyPillows_Arse
	// CCam::Process_Look_At_Cars
	// CCam::Process_CheesyZoom
	// CCam::Process_Aiming
	void Process_Bill(const CVector &CameraTarget, Real TargetOrientation, Real SpeedVar, Real TargetSpeedVar);
	void Process_Im_The_Passenger_Woo_Woo(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_Blood_On_The_Tracks(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_Cam_Running_Side_Train(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_Cam_On_Train_Roof(const CVector &CameraTarget, Real TargetOrientation, Real, Real);

	// custom stuff
	void Process_FollowPed_Rotation(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
	void Process_FollowCar_SA(const CVector &CameraTarget, Real TargetOrientation, Real, Real);
};

VALIDATE_SIZE(CCam, 0x1A4);

class CCamPathSplines
{
public:
	enum {MAXPATHLENGTH=800};
	Real m_arr_PathData[MAXPATHLENGTH];
	CCamPathSplines(void);
};

struct CTrainCamNode
{
	CVector m_cvecCamPosition;
	CVector m_cvecPointToLookAt;
	CVector m_cvecMinPointInRange;
	CVector m_cvecMaxPointInRange;
	Real m_fDesiredFOV;
	Real m_fNearClip;
};

struct CQueuedMode
{
	int16 Mode;
	Real Duration;
	int16 MinZoom;
	int16 MaxZoom;
};

enum
{
	LOOKING_BEHIND,
	LOOKING_LEFT,
	LOOKING_RIGHT,
	LOOKING_FORWARD,
};

enum
{
	// TODO: find better names
	FADE_0,	// faded in
	FADE_1,	// mid fade
	FADE_2,	// faded out

	// Direction
	FADE_OUT = 0,
	FADE_IN,
	FADE_NONE
};

enum
{
	MOTION_BLUR_NONE = 0,
	MOTION_BLUR_SNIPER,
	MOTION_BLUR_LIGHT_SCENE,
	MOTION_BLUR_SECURITY_CAM,
	MOTION_BLUR_CUT_SCENE,
	MOTION_BLUR_INTRO,
	MOTION_BLUR_INTRO2,
	MOTION_BLUR_SNIPER_ZOOM,
	MOTION_BLUR_INTRO3,
	MOTION_BLUR_INTRO4,
};

enum
{
	NONE = 0,
	INTERPOLATION,
	JUMP_CUT
};

enum
{
	CAMCONTROL_GAME,
	CAMCONTROL_SCRIPT,
	CAMCONTROL_OBBE
};

class CCamera : public CPlaceable
{
public:
	bool m_bAboveGroundTrainNodesLoaded;
	bool m_bBelowGroundTrainNodesLoaded;
	bool m_bCamDirectlyBehind;
	bool m_bCamDirectlyInFront;
	bool m_bCameraJustRestored;
	bool m_bcutsceneFinished;
	bool m_bCullZoneChecksOn;
	bool m_bFirstPersonBeingUsed;
	bool m_bUnknown;
	bool m_bIdleOn;
	bool m_bInATunnelAndABigVehicle;
	bool m_bInitialNodeFound;
	bool m_bInitialNoNodeStaticsSet;
	bool m_bIgnoreFadingStuffForMusic;
	bool m_bPlayerIsInGarage;
	bool m_bJustCameOutOfGarage;
	bool m_bJustInitalised;
	bool m_bJust_Switched;
	bool m_bLookingAtPlayer;
	bool m_bLookingAtVector;
	bool m_bMoveCamToAvoidGeom;
	bool m_bObbeCinematicPedCamOn;
	bool m_bObbeCinematicCarCamOn;
	bool m_bRestoreByJumpCut;
	bool m_bUseNearClipScript;
	bool m_bStartInterScript;
	bool m_bStartingSpline;
	bool m_bTargetJustBeenOnTrain;
	bool m_bTargetJustCameOffTrain;
	bool m_bUseSpecialFovTrain;
	bool m_bUseTransitionBeta;
	bool m_bUseScriptZoomValuePed;
	bool m_bUseScriptZoomValueCar;
	bool m_bWaitForInterpolToFinish;
	bool m_bItsOkToLookJustAtThePlayer;
	bool m_bWantsToSwitchWidescreenOff;
	bool m_WideScreenOn;
	bool m_1rstPersonRunCloseToAWall;
	bool m_bHeadBob;
	bool m_bFailedCullZoneTestPreviously;

	bool m_FadeTargetIsSplashScreen;

	bool WorldViewerBeingUsed;
	uint8 ActiveCam;
	uint32 m_uiCamShakeStart;
	uint32 m_uiFirstPersonCamLastInputTime;

	uint32 m_uiLongestTimeInMill;
	uint32 m_uiNumberOfTrainCamNodes;
	uint8   m_uiTransitionJUSTStarted;
	uint8   m_uiTransitionState;        // 0:one mode 1:transition

	uint32 m_uiTimeLastChange;
	uint32 m_uiTimeWeEnteredIdle;
	uint32 m_uiTimeTransitionStart;
	uint32 m_uiTransitionDuration;
	int m_BlurBlue;
	int m_BlurGreen;
	int m_BlurRed;
	int m_BlurType;

	uint32    unknown;	// some counter having to do with music
	int m_iWorkOutSpeedThisNumFrames;
	int m_iNumFramesSoFar;


	int m_iCurrentTrainCamNode;
	int m_motionBlur;
	int m_imotionBlurAddAlpha;
	int m_iCheckCullZoneThisNumFrames;
	int m_iZoneCullFrameNumWereAt;
	int WhoIsInControlOfTheCamera;

	Real CamFrontXNorm;
	Real CamFrontYNorm;
#ifdef FIX_BUGS
	int32 CarZoomIndicator;
#else
	Real CarZoomIndicator;
#endif
	Real CarZoomValue;
	Real CarZoomValueSmooth;

	Real DistanceToWater;
#ifndef PS2_CAM_TRANSITION
	Real FOVDuringInter;
#endif
	Real LODDistMultiplier;
	Real GenerationDistMultiplier;
#ifndef PS2_CAM_TRANSITION
	Real m_fAlphaSpeedAtStartInter;
	Real m_fAlphaWhenInterPol;
	Real m_fAlphaDuringInterPol;
	Real m_fBetaDuringInterPol;
	Real m_fBetaSpeedAtStartInter;
	Real m_fBetaWhenInterPol;
	Real m_fFOVWhenInterPol;
	Real m_fFOVSpeedAtStartInter;
	Real m_fStartingBetaForInterPol;
	Real m_fStartingAlphaForInterPol;
#endif
	Real m_PedOrientForBehindOrInFront;
	Real m_CameraAverageSpeed;
	Real m_CameraSpeedSoFar;
	Real m_fCamShakeForce;
	Real m_fCarZoomValueScript;
	Real m_fFovForTrain;
	Real m_fFOV_Wide_Screen;
	Real m_fNearClipScript;
	Real m_fOldBetaDiff;
	Real m_fPedZoomValue;

	Real m_fPedZoomValueScript;
	Real m_fPedZoomValueSmooth;
	Real m_fPositionAlongSpline;
	Real m_ScreenReductionPercentage;
	Real m_ScreenReductionSpeed;
	Real m_AlphaForPlayerAnim1rstPerson;
	Real Orientation;
#ifdef FIX_BUGS
	int32 PedZoomIndicator;
#else
	Real PedZoomIndicator;
#endif
	Real PlayerExhaustion;
	Real SoundDistUp, SoundDistLeft, SoundDistRight;
	Real SoundDistUpAsRead, SoundDistLeftAsRead, SoundDistRightAsRead;
	Real SoundDistUpAsReadOld, SoundDistLeftAsReadOld, SoundDistRightAsReadOld;
	Real m_fWideScreenReductionAmount;
	Real m_fStartingFOVForInterPol;

	// not static yet
	Real m_fMouseAccelHorzntl;// acceleration multiplier for 1st person controls
	Real m_fMouseAccelVertical;// acceleration multiplier for 1st person controls
	Real m_f3rdPersonCHairMultX;
	Real m_f3rdPersonCHairMultY;


	CCam Cams[3];
	CGarage *pToGarageWeAreIn;
	CGarage *pToGarageWeAreInForHackAvoidFirstPerson;
	CQueuedMode m_PlayerMode;
	CQueuedMode PlayerWeaponMode;
	CVector m_PreviousCameraPosition;
	CVector m_RealPreviousCameraPosition;
	CVector m_cvecAimingTargetCoors;
	CVector m_vecFixedModeVector;
	CVector m_vecFixedModeSource;
	CVector m_vecFixedModeUpOffSet;
	CVector m_vecCutSceneOffset;
#ifndef PS2_CAM_TRANSITION
	CVector m_cvecStartingSourceForInterPol;
	CVector m_cvecStartingTargetForInterPol;
	CVector m_cvecStartingUpForInterPol;
	CVector m_cvecSourceSpeedAtStartInter;
	CVector m_cvecTargetSpeedAtStartInter;
	CVector m_cvecUpSpeedAtStartInter;
	CVector m_vecSourceWhenInterPol;
	CVector m_vecTargetWhenInterPol;
	CVector m_vecUpWhenInterPol;
#endif
	CVector m_vecGameCamPos;
#ifndef PS2_CAM_TRANSITION
	CVector SourceDuringInter;
	CVector TargetDuringInter;
	CVector UpDuringInter;
#endif
	RwCamera *m_pRwCamera;
	CEntity *pTargetEntity;
	CCamPathSplines m_arrPathArray[MAX_NUM_OF_SPLINETYPES];
	CTrainCamNode m_arrTrainCamNode[MAX_NUM_OF_NODES];
	CMatrix m_cameraMatrix;
	bool m_bGarageFixedCamPositionSet;
	bool m_vecDoingSpecialInterPolation;
	bool m_bScriptParametersSetForInterPol;
	bool m_bFading;
	bool m_bMusicFading;
	CMatrix m_viewMatrix;
	CVector m_vecFrustumNormals[4];
	CVector m_vecOldSourceForInter;
	CVector m_vecOldFrontForInter;
	CVector m_vecOldUpForInter;
	Real m_vecOldFOVForInter;
	Real m_fFLOATingFade;
	Real m_fFLOATingFadeMusic;
	Real m_fTimeToFadeOut;
	Real m_fTimeToFadeMusic;
	Real m_fFractionInterToStopMoving;
	Real m_fFractionInterToStopCatchUp;
	Real m_fGaitSwayBuffer;
	Real m_fScriptPercentageInterToStopMoving;
	Real m_fScriptPercentageInterToCatchUp;

	uint32  m_fScriptTimeForInterPolation;


	int16   m_iFadingDirection;
	int     m_iModeObbeCamIsInForCar;
	int16   m_iModeToGoTo;
	int16   m_iMusicFadingDirection;
	int16   m_iTypeOfSwitch;

	uint32 m_uiFadeTimeStarted;
	uint32 m_uiFadeTimeStartedMusic;

	static bool m_bUseMouse3rdPerson;
#ifdef FREE_CAM
	static bool bFreeCam;
#endif

	// High level and misc
	CCamera(void);
	CCamera(Real);
	void Init(void);
	void Process(void);
	void CamControl(void);
	void UpdateTargetEntity(void);
	void UpdateSoundDistances(void);
	void InitialiseCameraForDebugMode(void);
	void CamShake(Real strength, Real x, Real y, Real z);
	bool Get_Just_Switched_Status() { return m_bJust_Switched; }

	// Who's in control
	void TakeControl(CEntity *target, int16 mode, int16 typeOfSwitch, int32 controller);
	void TakeControlNoEntity(const CVector &position, int16 typeOfSwitch, int32 controller);
	void TakeControlWithSpline(int16 typeOfSwitch);
	void Restore(void);
	void RestoreWithJumpCut(void);
	void SetCamPositionForFixedMode(const CVector &Source, const CVector &UppOffSet);

	// Transition
	void StartTransition(int16 mode);
	void StartTransitionWhenNotFinishedInter(int16 mode);
	void StoreValuesDuringInterPol(CVector &source, CVector &target, CVector &up, Real &FOV);

	// Widescreen borders
	void SetWideScreenOn(void);
	void SetWideScreenOff(void);
	void ProcessWideScreenOn(void);
	void DrawBordersForWideScreen(void);

	// Obbe's cam
	bool IsItTimeForNewcam(int32 obbeMode, int32 time);
	bool TryToStartNewCamMode(int32 obbeMode);
	void DontProcessObbeCinemaCamera(void);
	void ProcessObbeCinemaCameraCar(void);
	void ProcessObbeCinemaCameraPed(void);

	// Train
	void LoadTrainCamNodes(char const *name);
	void Process_Train_Camera_Control(void);

	// Script
	void LoadPathSplines(int file);
	void FinishCutscene(void);
	Real GetPositionAlongSpline(void) { return m_fPositionAlongSpline; }
	uint32 GetCutSceneFinishTime(void);
	void SetCamCutSceneOffSet(const CVector &pos);
	void SetPercentAlongCutScene(Real percent);
	void SetParametersForScriptInterpolation(Real stopMoving, Real catchUp, int32 time);
	void SetZoomValueFollowPedScript(int16 dist);
	void SetZoomValueCamStringScript(int16 dist);
	void SetNearClipScript(Real);

	// Fading
	void ProcessFade(void);
	void ProcessMusicFade(void);
	void Fade(Real timeout, int16 direction);
	void SetFadeColour(uint8 r, uint8 g, uint8 b);
	bool GetFading(void);
	int GetFadingDirection(void);
	int GetScreenFadeStatus(void);

	// Motion blur
	void RenderMotionBlur(void);
	void SetMotionBlur(int r, int g, int b, int a, int type);
	void SetMotionBlurAlpha(int a);

	// Player looking and aiming
	int GetLookDirection(void);
	bool GetLookingForwardFirstPerson(void);
	bool GetLookingLRBFirstPerson(void);
	void SetCameraDirectlyInFrontForFollowPed_CamOnAString(void);
	void SetCameraDirectlyBehindForFollowPed_CamOnAString(void);
	void SetNewPlayerWeaponMode(int16 mode, int16 minZoom, int16 maxZoom);
	void ClearPlayerWeaponMode(void);
	void UpdateAimingCoors(CVector const &coors);
	bool Find3rdPersonCamTargetVector(Real dist, CVector pos, CVector &source, CVector &target);
	Real Find3rdPersonQuickAimPitch(void);

	// Physical camera
	void SetRwCamera(RwCamera *cam);
	const CMatrix& GetCameraMatrix(void) { return m_cameraMatrix; }
	CVector &GetGameCamPosition(void) { return m_vecGameCamPos; }
	void CalculateDerivedValues(void);
	bool IsPointVisible(const CVector &center, const CMatrix *mat);
	bool IsSphereVisible(const CVector &center, Real radius, Const CMatrix *mat);
	bool IsSphereVisible(const CVector &center, Real radius);
	bool IsBoxVisible(CVUVECTOR *box, const CMatrix *mat);
};

VALIDATE_SIZE(CCamera, 0xE9D8);

extern CCamera TheCamera;

void CamShakeNoPos(CCamera*, Real);
void MakeAngleLessThan180(Real &Angle);
void WellBufferMe(Real Target, Real *CurrentValue, Real *CurrentSpeed, Real MaxSpeed, Real Acceleration, bool IsAngle);
