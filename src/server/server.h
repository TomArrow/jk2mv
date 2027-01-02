#if defined (_MSC_VER) && (_MSC_VER >= 1020)
#pragma once
#endif

#define SVDEMO

#if !defined(SERVER_H_INC)
#define SERVER_H_INC


#include "../qcommon/qcommon.h"
#include "../game/g_public.h"
#include "../game/bg_public.h"
#include "../qcommon/cm_public.h"

#include "../api/mvapi.h"
#include <memory>


// serverside multiview protocol version (client should be able to read older ones ideally)
//
// versions:
// 1 = initial version
// 2 = added some robustness against badly cut demos, which made playback completely impossible on v1
// 3 = added information to more reliably reconstruct the main player's POV
// 4 = deduplication of identical values in entityState and playerState
// 5 = deduplication of multiple playerstates with the same clientnum (spectators)
//
#define MV_PROTOCOL_VERSION	5 
#define MV_AUTORECORD_CLIENT 31 // the default client used for recording serverside multiview demos. it's always fixed even if that client slot isn't actually used. this is so the reading client has a clc.clientnum he can rely on.

#ifdef USE_MULTIVIEW
#define GHOSTCLIENTS 1 // count of fake pseudo-clients that are slapped behind svs.clients[sv_maxclients->integer-1] for convenience. e.g. to record demos to.
#else
#define GHOSTCLIENTS 0
#endif


//=============================================================================

#define	PERS_SCORE				0		// !!! MUST NOT CHANGE, SERVER AND
										// GAME BOTH REFERENCE !!!

#define	MAX_ENT_CLUSTERS		16

#define	MAX_SNAPSHOT_ENTITIES_SERVER	1023	// for clients that accept more than 256, and to prioritize better on very crowded maps. 1023 is the EOF, so can only do max of 1023 for sure

typedef struct svEntity_s {
	struct worldSector_s *worldSector;
	struct svEntity_s *nextEntityInWorldSector;

	entityState_t	baseline;		// for delta compression of initial sighting
	int			numClusters;		// if -1, use headnode instead
	int			clusternums[MAX_ENT_CLUSTERS];
	int			lastCluster;		// if all the clusters don't fit in clusternums
	int			areanum, areanum2;
	int			snapshotCounter;	// used to prevent double adding from portal views
} svEntity_t;

typedef enum {
	MSG_ALL,
	MSG_DEMO,
	MSG_CLIENT,
} messageType_t;

typedef enum {
	SS_DEAD,			// no map loaded
	SS_LOADING,			// spawning level entities
	SS_GAME				// actively running
} serverState_t;

typedef struct {
	serverState_t	state;
	qboolean		restarting;			// if true, send configstring changes during SS_LOADING
	int				serverId;			// changes each server start
	int				restartedServerId;	// serverId before a map_restart
	int				checksumFeed;		//
	int				snapshotCounter;	// incremented for each snapshot built
	int				timeResidual;		// <= 1000 / sv_frame->value
	int				gameTimeResidual;	// related to sv_gameFps
	//int				gameTimeResidualBot;// related to sv_gameFps
	int				nextFrameTime;		// when time > nextFrameTime, process world
	struct cmodel_s	*models[MAX_MODELS];
	const char		*configstrings[MAX_CONFIGSTRINGS];
	svEntity_t		svEntities[MAX_GENTITIES];

	const char		*entityParsePoint;	// used during game VM init

	// the game virtual machine will update these on init and changes
	sharedEntity_t	*gentities;
	size_t			gentitySize;
	int				num_entities;		// current number, <= MAX_GENTITIES

	void			*gameClients;
	int				gameClientSize;		// will be > sizeof(playerState_t) due to game private data

	int				restartTime;
	int				time;				// game module physics time

	int				http_port;
	int				saberBlockCounter;	// for mv_fixturretcrash
	int				saberBlockTime;		// for mv_fixturretcrash

	mvsharedEntity_t *gentitiesMV;
	int				  gentitySizeMV;

	int				fixes;
	int				resetServerTime;	// Reset sv.time on map change.
										// 0 = cvar, 1 = always, 2 = never
	qboolean		vmPlayerSnapshots;

	time_t			realMapTimeStarted;	// time the current map was started
	qboolean		demosPruned; // whether or not existing demos were cleaned up already

	qboolean		submodelBypass;

	qboolean		svsTimeWrapped;		// can happen, unluck
} server_t;


typedef byte entMask_t[MAX_GENTITIES / 8];

typedef struct {
	int				areabytes;
	byte			areabits[MAX_MAP_AREA_BYTES];		// portalarea visibility bits
	playerState_t	ps;
	int				num_entities;
	int64_t			first_entity;		// into the circular sv_packet_entities[]
										// the entities MUST be in increasing state number
										// order, otherwise the delta compression will fail
	int64_t			messageSent;		// time the message was transmitted
	int64_t			messageAcked;		// time the message was acked
	int				messageSize;		// used to rate drop packets
#ifdef USE_MULTIVIEW
	qboolean		multiview;
	qboolean		rescueable;
	int				version;
	//int				mergeMask;
	int				first_psf;				// first playerState index
	int				num_psf;				// number of playerStates to send
	byte			psMask[MAX_CLIENTS / 8];	// playerState mask
	int				normalSnapshotOldFrame;
	int				dedupeSuccessMaskMerged;

	// stuff to restore the main player for other views:
	int				ownEntityEType;
	entMask_t		ownEntmask; // for main client;
	byte			ownEventInfo[MULTIVIEW_MAX_PS_ENTITY_EVENT_RESTORE];
#endif
} clientSnapshot_t;

/* do we need this for anything? original ones from the code
typedef struct {
	int				areabytes;
	byte			areabits[MAX_MAP_AREA_BYTES];		// portalarea visibility bits
	playerState_t	ps;
	int				num_entities;
	int				first_entity;		// into the circular sv_packet_entities[]
										// the entities MUST be in increasing state number
										// order, otherwise the delta compression will fail
	int				messageSent;		// time the message was transmitted
	int				messageAcked;		// time the message was acked
	int				messageSize;		// used to rate drop packets
} clientSnapshot_t;

typedef struct {
	int				areabytes;
	byte			areabits[MAX_MAP_AREA_BYTES];		// portalarea visibility bits
	playerState15_t	ps;
	int				num_entities;
	int				first_entity;		// into the circular sv_packet_entities[]
	// the entities MUST be in increasing state number
	// order, otherwise the delta compression will fail
	int				messageSent;		// time the message was transmitted
	int				messageAcked;		// time the message was acked
	int				messageSize;		// used to rate drop packets
} clientSnapshot15_t;
*/

#ifdef USE_MULTIVIEW

//#define MAX_MV_FILES 4096 // for directory caching


typedef struct psFrame_s {
	int				clientSlot;
	int				areabytes;
	byte			areabits[MAX_MAP_AREA_BYTES]; // portalarea visibility bits
	playerState_t	ps;
	entMask_t		entMask;
	int				dedupeSuccessMask;
} psFrame_t;

#endif // USE_MV

typedef enum {
	CS_FREE,		// can be reused for a new connection
	CS_ZOMBIE,		// client has been disconnected, but don't reuse
					// connection for a couple seconds
	CS_CONNECTED,	// has been assigned to a client_t, but no gamestate yet
	CS_PRIMED,		// gamestate has been sent, but client hasn't sent a usercmd
	CS_ACTIVE		// client is fully in game
} clientState_t;

#ifdef SVDEMO
// struct to hold demo data for a single demo
typedef struct {
	char		demoName[MAX_OSPATH];
	qboolean	demorecording;
	qboolean	demowaiting;	// don't record until a non-delta message is sent
	int			minDeltaFrame;	// the first non-delta frame stored in the demo.  cannot delta against frames older than this
	fileHandle_t	demofile;
	qboolean	isBot;
	int			botReliableAcknowledge; // for bots, need to maintain a separate reliableAcknowledge to record server messages into the demo file
	int			clientDemoReliableAcknowledge; // for clients when sv_demoSpaceSaving is 1
	struct {
		// this is basically the equivalent of the demowaiting and minDeltaFrame values above, except it's for the demo pre-record feature and will be done every sv_demoPreRecordKeyframeDistance seconds.
		qboolean keyframeWaiting;
		int minDeltaFrame;

		int lastKeyframeTime; // When was the last keyframe (gamestate followed by non-delta frames) saved? If more than sv_demoPreRecordKeyframeDistance, we make a new keyframe.
	} preRecord;
	struct {
		// for debug/developer prints
		int		totalSizeClient;
		int		totalSizeDemo;
		int		sampleCount;
	}spaceSaving;
	int			lastSnap;
} demoInfo_t;

//typedef std::vector<bufferedMessageContainer_t>::iterator demoPreRecordBufferIt;
typedef std::vector<std::unique_ptr<bufferedMessageContainer_t>>::iterator demoPreRecordBufferIt;
#endif

typedef struct leakyBucket_s {
	int64_t				lastTime;
	unsigned short		burst;
} leakyBucket_t;

typedef enum checkedNumberType_s {
	CHECKEDTYPE_RATE,
	CHECKEDTYPE_SNAPS,
	CHECKEDTYPE_TYPECOUNT,
} checkedNumberType_t;

typedef struct client_s {
	clientState_t	state;
	char			userinfo[MAX_INFO_STRING];		// name, etc
	char			userinfoPostponed[MAX_INFO_STRING];

	char			reliableCommands[MAX_RELIABLE_COMMANDS][MAX_STRING_CHARS];
#ifdef USE_MULTIVIEW
	int				reliableCommandRecipients[MAX_RELIABLE_COMMANDS]; // for the multiview recorder fake client. we collect commands intended for various players, and then remember via extension in the netcode which command is for who. this is a bitmask of players receiving this.
	int				reliableCommandHashes[MAX_RELIABLE_COMMANDS]; // also for the multiview recorder. to quickly compare whether a command was already recorded, we check the hash.
#endif
	int				reliableSequence;		// last added reliable message, not necesarily sent or acknowledged yet
	int				reliableAcknowledge;	// last acknowledged reliable message
	int				reliableSent;			// last sent reliable message, not necesarily acknowledged yet
	int				messageAcknowledge;

	int				gamestateMessageNum;	// netchan->outgoingSequence of gamestate
	int				challenge;

	usercmd_t		lastUsercmd;
	int				lastMessageNum;		// for delta compression
	int				lastClientCommand;	// reliable client message sequence
	char			lastClientCommandString[MAX_STRING_CHARS];
	sharedEntity_t	*gentity;			// SV_GentityNum(clientnum)
	char			name[MAX_NAME_LENGTH];			// extracted from userinfo, high bits masked

	// downloading
	char			downloadName[MAX_QPATH]; // if not empty string, we are downloading
	fileHandle_t	download;			// file being downloaded
 	int				downloadSize;		// total bytes (can't use EOF because of paks)
	int				downloadCount;		// bytes sent
	int				downloadClientBlock;	// last block we sent to the client, awaiting ack
	int				downloadCurrentBlock;	// current block number
	int				downloadXmitBlock;	// last block we xmited
	unsigned char	*downloadBlocks[MAX_DOWNLOAD_WINDOW];	// the buffers for the download blocks
	int				downloadBlockSize[MAX_DOWNLOAD_WINDOW];
	qboolean		downloadEOF;		// We have sent the EOF block
	int64_t			downloadSendTime;	// svs.time we last got an ack from the client

	int				deltaMessage;		// frame last client usercmd message
	int				deltaMessageWarning;	// for debugging: avoid spamming "delta request from out of date blahblah". 1= out of date packet. 2=out of date entities. reset when deltamessage changes
	int64_t			deltaMessageWarningLast;	// svs.time of last such warning
	int64_t			nextReliableTime;	// svs.time when another reliable command will be allowed
	int64_t			lastPacketTime;		// svs.time when packet was last received
	int64_t			lastConnectTime;	// svs.time when connection started
	int64_t			nextSnapshotTime;	// send another snapshot when svs.time >= nextSnapshotTime
	qboolean		rateDelayed;		// true if nextSnapshotTime was set based on rate instead of snapshotMsec
	int				timeoutCount;		// must timeout a few frames in a row so debugging doesn't break
	clientSnapshot_t	frames[PACKET_BACKUP];	// updates can be delta'd from here
	int				ping;
	int				rate;				// bytes / second
	int				snaps;
	int				snapshotMsec;		// requests a snapshot every snapshotMsec unless rate choked
	int				snapshotMsecSpec;		// same as snapshotMsec but specifically for spectators (can allow more leeway)
	int				pureAuthentic;
	netchan_t		netchan;
	int				oldServerTime;		// client server time before map change
	leakyBucket_t	cmdBucket;			// for command flood protection
	leakyBucket_t	cmdBucketSaveposRespos;			// for command flood protection of respos/savepos

	int64_t			lastUserInfoChange; //if > svs.time && count > x, deny change -rww
	int				lastUserInfoCount; //allow a certain number of changes within a certain time period -rww

	int				invalidValues;		// checkedNumberType_t
	int64_t			lastInvalidValuesWarning; // svs.time of last invalid values warning
	qboolean		ancientClient;		// we tried to set "ui_singlePlayerActive" via CVAR_SYSTEMINFO and succeeded. warn the user to update.

#ifdef SVDEMO
	demoInfo_t		demo;
#endif

	qboolean		zombified;
	int				customSnapEntCount; // client requested to not have the snapshot entity count limited to 256

	int64_t			lastPingHackWarning;
	int64_t			lastPingHackPublicWarning;

	int				mode; // tracking game mode for tommyternal. 5 is ironman
	qboolean		nwhClient; // if sv_allowNWHClients 1, NWH clients may connect. They have hexcolors, so do some magic with that.
	qboolean		nwhClientNotified; // send the user a quick message that this is not an nwh server

	int64_t			lastSeenActive;

#ifdef USE_MULTIVIEW
    struct {
        int				protocol;
		int64_t			lastFullPSMask;
		int64_t			lastNonDelta;
        //int				scoreQueryTime;
        //int				lastRecvTime; // any received command
        //int				lastSentTime; // any sent command
#ifdef USE_MV_ZCMD
        //  command compression
		struct			{
			int			deltaSeq;
			lzctx_t		ctx;
			lzstream_t	stream[ MAX_RELIABLE_COMMANDS ];
		} z;
#endif
        //qboolean		recorder;

    } multiview;
	qboolean	isMultiviewRecorder; // is a post-maxclients ghost client specifically to record multiview demos to serverside
#endif // USE_MV
} client_t;

//=============================================================================


// MAX_CHALLENGES is made large to prevent a denial
// of service attack that could cycle all of them
// out before legitimate users connected
#define	MAX_CHALLENGES	2048
// Allow a certain amount of challenges to have the same IP address
// to make it a bit harder to DOS one single IP address from connecting
// while not allowing a single ip to grab all challenge resources
#define MAX_CHALLENGES_MULTI (MAX_CHALLENGES / 2)

typedef struct challenge_s {
	netadr_t	adr;
	int			challenge;
	int			clientChallenge;		// challenge number coming from the client
	int64_t		time;				// time the last packet was sent to the autherize server
	int64_t			pingTime;			// time the challenge response was sent to client
	qboolean	wasrefused;
	qboolean	connected;
} challenge_t;


#define	MAX_MASTERS	8				// max recipients for heartbeat packets


// this structure will be cleared only when the game dll changes
typedef struct {
	qboolean	initialized;				// sv_init has completed

	int64_t		time;						// will be strictly increasing across level changes

	int			snapFlagServerBit;			// ^= SNAPFLAG_SERVERCOUNT every SV_SpawnServer()

	client_t	*clients;					// [sv_maxclients->integer];
	int64_t		numSnapshotEntities;		// sv_maxclients->integer*PACKET_BACKUP*MAX_PACKET_ENTITIES
	int64_t		nextSnapshotEntities;		// next snapshotEntities to use
	entityState_t	*snapshotEntities;		// [numSnapshotEntities]
	int64_t		nextHeartbeatTime;
	challenge_t	challenges[MAX_CHALLENGES];	// to prevent invalid IPs from connecting
	netadr_t	redirectAddress;			// for rcon return messages

	int64_t		snapshotFrame;				// incremented on each frame, to mark generated clientPVS and prevent regeneration

#ifdef USE_MULTIVIEW
	int64_t		numSnapshotPSF;				// sv_democlients->integer*PACKET_BACKUP*MAX_CLIENTS
	int64_t		nextSnapshotPSF;			// next snapshotPS to use
	//int			modSnapshotPSF;				// clamp value
	psFrame_t	*snapshotPSF;				// [numSnapshotPS]
	//qboolean	emptyFrame;					// true if no game logic run during SV_Frame()
	int64_t		lastTimeActivePlayers;
	qboolean	shouldMultiviewRecord;
	int			multiviewActiveClient;
#endif // USE_MV

	struct {
		bool enabled;
		int64_t disableUntil;
	} hibernation;							// handle hibernation mode data
} serverStatic_t;

//=============================================================================

extern	serverStatic_t	svs;				// persistant server info across maps
extern	server_t		sv;					// cleared each map
extern	vm_t			*gvm;				// game virtual machine

extern	cvar_t	*com_coolApi_supported_game_userCmdStoreVersion;
extern	cvar_t	*com_coolApi_supported_game;
extern	cvar_t	*com_coolApi_supported_game_vmflags;
extern	cvar_t	*sv_fps;
extern	cvar_t	*sv_gameFps;
extern	cvar_t	*sv_gameFpsAllowIrregular;
extern	cvar_t	*sv_gameFpsSpecFix; // bitmask: 1 = call game spectator run frame if supported. 2 = hack update followers serverside.
//extern	cvar_t	*sv_botFps;
//extern	cvar_t	*sv_botFpsAllowIrregular;
extern	cvar_t	*sv_trueRandomSeed; // generate a truly random seed for game module. 1 = for library vm, 2 = always even qvm (is this ok?)
extern	cvar_t	*sv_timeout;
extern	cvar_t	*sv_zombietime;
extern	cvar_t	*sv_rconPassword;
extern	cvar_t	*sv_rconUser;
extern	cvar_t	*sv_privatePassword;
extern	cvar_t	*sv_allowDownload;
extern	cvar_t	*mv_httpdownloads;
extern	cvar_t	*mv_httpserverport;


#ifdef USE_MULTIVIEW
//extern	fileHandle_t	sv_demoFile;
//extern	char	sv_demoFileName[ MAX_OSPATH ];
//extern	char	sv_demoFileNameLast[ MAX_OSPATH ];

//extern	int		sv_demoClientID;
//extern	int		sv_lastAck;
//extern	int		sv_lastClientSeq;

extern	cvar_t	*sv_mvClients;
extern	cvar_t	*sv_mvPassword;
extern	cvar_t	*sv_mvMaxVersion;
extern	cvar_t	*sv_mvNonDeltaInterval;
//extern	cvar_t	*sv_demoFlags;
extern	cvar_t	*sv_mvAutoRecord;
extern	cvar_t	*sv_mvAutoRecordUcmds;
extern	cvar_t	*sv_mvAutoRecordUcmdBufferLimit;
extern	cvar_t	*sv_mvAutoRecordSnaps;
extern	cvar_t	*sv_mvAutoRecordMinActiveClients;
extern	cvar_t	*sv_mvAutoRecordAfkStopDelay;

//extern	cvar_t	*sv_mvFileCount;
//extern	cvar_t	*sv_mvFolderSize;

#endif // USE_MV


extern	cvar_t	*sv_maxclients;
extern	cvar_t	*sv_privateClients;
extern	cvar_t	*sv_hostname;
extern	cvar_t	*sv_master[MAX_MASTER_SERVERS];
extern	cvar_t	*sv_reconnectlimit;
extern	cvar_t	*sv_showloss;
extern	cvar_t	*sv_padPackets;
extern	cvar_t	*sv_killserver;
extern	cvar_t	*sv_mapname;
extern	cvar_t	*sv_mapChecksum;
extern	cvar_t	*sv_serverid;
extern	cvar_t	*sv_gameStartUnixTime;
extern	cvar_t	*sv_minSnaps;
extern	cvar_t	*sv_minSnapsSpec;
extern	cvar_t	*sv_maxSnaps;
extern	cvar_t	*sv_enforceSnaps;
extern	cvar_t	*sv_enforceSnapsDebug; // Generate all snapshots but only actually send the messages according to max snaps etc
extern	cvar_t	*sv_minRate;
extern	cvar_t	*sv_maxRate;
extern	cvar_t	*sv_maxOOBRate;
extern	cvar_t	*sv_minPing;
extern	cvar_t	*sv_maxPing;
extern	cvar_t	*sv_gametype;
extern	cvar_t	*sv_pure;
extern	cvar_t	*sv_floodProtect;
extern	cvar_t	*sv_floodProtectSaveposRespos;
extern	cvar_t	*sv_allowAnonymous;
extern	cvar_t	*sv_needpass;
extern	cvar_t	*mv_serverversion;
extern	cvar_t	*sv_hibernateFps;
extern	cvar_t	*mv_apiConnectionless;
extern	cvar_t	*sv_pingFix;
extern	cvar_t	*sv_maxPacketUserCmds;
extern	cvar_t	*sv_autoWhitelist;
extern	cvar_t	*sv_dynamicSnapshots;
extern	cvar_t	*sv_snapShotPacketBackup;
extern	cvar_t	*sv_snapShotEntitiesBackup;

#ifdef SVDEMO
extern	cvar_t* sv_autoDemo;
extern	cvar_t* sv_autoDemoBots;
extern	cvar_t* sv_autoDemoNewPaths;
extern	cvar_t* sv_autoDemoShortPaths;
extern	cvar_t* sv_autoDemoMaxMaps;
extern	cvar_t* sv_demoSpaceSaving;
extern	cvar_t* sv_demoPreRecord;
extern	cvar_t* sv_demoPreRecordBots;
extern	cvar_t* sv_demoPreRecordTime;
extern	cvar_t* sv_demoPreRecordKeyframeDistance;
extern	cvar_t* sv_demoWriteMeta;
#endif

extern	cvar_t* sv_ucmdSendback;
extern	cvar_t* sv_ucmdSendbackMinCount;

extern	cvar_t* sv_crossServerCommands;
extern	cvar_t* sv_crossServerCommandRemoteServer;
extern	cvar_t* sv_crossServerCommandPassword;
extern	cvar_t* sv_crossServerCommandIdent;

extern	cvar_t* sv_specAllEnts;

extern	cvar_t* sv_allowNWHClients;
extern	cvar_t* sv_allowNWHClientsShortPrefix;

extern	cvar_t* sv_autoRecover;
extern	cvar_t* sv_autoRecoverWait;
extern	cvar_t* sv_autoRecoverMap;

// toggleable fixes
extern	cvar_t	*mv_fixnamecrash;
extern	cvar_t	*mv_fixforcecrash;
extern	cvar_t	*mv_fixgalaking;
extern	cvar_t	*mv_fixbrokenmodels;
extern	cvar_t	*mv_fixturretcrash;
extern	cvar_t	*mv_blockchargejump;
extern	cvar_t	*mv_blockspeedhack;
extern	cvar_t	*mv_fixsaberstealing;
extern	cvar_t	*mv_fixplayerghosting;

// jk2mv engine flags
extern	cvar_t	*mv_resetServerTime;

//===========================================================

//
// sv_main.c
//
void SV_FinalMessage (char *message);
void QDECL SV_SendServerCommand( client_t *cl, PRINTF_FORMAT_STRING const char *fmt, ...) __attribute__ ((format (printf, 2, 3)));
void QDECL SV_SendServerCommandIncludingFollowers( client_t *cl, PRINTF_FORMAT_STRING const char *fmt, ...) __attribute__ ((format (printf, 2, 3)));


void SV_AddOperatorCommands (void);
void SV_RemoveOperatorCommands (void);


void SV_MasterHeartbeat (void);
void SV_MasterShutdown (void);

qboolean MVAPI_GetConnectionlessPacket(mvaddr_t *addr, char *buf, int bufsize);
qboolean MVAPI_SendConnectionlessPacket(const mvaddr_t *addr, const char *message);
qboolean MVAPI_DisableStructConversion(qboolean disable);
extern qboolean mvStructConversionDisabled;

qboolean SVC_RateLimit(leakyBucket_t *bucket, int64_t burst, int64_t period, int64_t now);
void SVC_LoadWhitelist( void );
void SVC_WhitelistAdr( netadr_t adr );
extern int serverUniqueCrossServerCommandsId;
bool SVC_CrossServerCommandsActive();
void SVC_CrossServerCommandForwardToSubscribers(netadr_t* addr, const char* rawString);
void SVC_CrossServerCommandsMaintenance();

//
// sv_init.c
//
void SV_SetConfigstring( int index, const char *val );
void SV_GetConfigstring( int index, char *buffer, int bufferSize );
int SV_AddConfigstring (const char *name, int start, int max);

void SV_SetUserinfo( int index, const char *val );
void SV_GetUserinfo( int index, char *buffer, int bufferSize );

void SV_ChangeMaxClients( void );
void SV_SpawnServer( char *server, qboolean killBots, ForceReload_e eForceReload );

void SV_InitMultiviewFakeBot( qboolean pseudoReconnect );



//
// sv_client.c
//
void SV_GetChallenge( netadr_t from );

void SV_DirectConnect( netadr_t from );

void SV_SendClientMapChange( client_t *client );
void SV_ExecuteClientMessage( client_t *cl, msg_t *msg );
void SV_UserinfoChanged( client_t *cl );

void SV_ClientEnterWorld( client_t *client, usercmd_t *cmd );
void SV_DropClient( client_t *drop, const char *reason );

void SV_ExecuteClientCommand( client_t *cl, const char *s, qboolean clientOK );
void SV_ClientThink (int client, const usercmd_t *cmd);

void SV_WriteDownloadToClient( client_t *cl , msg_t *msg );
void SV_CloseDownload( client_t *cl );

int SV_ClientRate( client_t *client );
int SV_ClientSnaps( client_t *client );
void SV_ClientUpdateSnaps( client_t *client );
const char* SV_ConvertHexColors(const char* input, qboolean NT);

//
// sv_ccmds.c
//
void SV_Heartbeat_f( void );
const char* SV_ByRconUser(const char* normal);
void SV_PrintRconUser(const char* start, qboolean onlyIfRcon);

void SV_RecordDemo(client_t* cl, char* demoName, qboolean clip, qboolean limitPastMS, unsigned int pastMS);
void SV_StopRecordDemo(client_t* client,demoInfo_t* demo, qboolean clip);
void SV_ClearClientDemoMeta(client_t* cl);
void SV_ClearClientDemoPreRecord(client_t* cl);
void SV_ClearAllDemoPreRecord();
void SV_AutoRecordDemo(client_t* cl);
void SV_StopAutoRecordDemos();
void SV_BeginAutoRecordDemos();
#ifdef USE_MULTIVIEW
void SV_StopMVAutoRecordDemo();
#endif

//
// sv_extensions.cpp
//
void SV_WriteCoolExtensionsToClient(msg_t* msg, client_t* cl, messageType_t msgType, qboolean doingSnapshot);
#ifdef USE_MULTIVIEW
void SV_ProcessMultiviewPlayerEntityDedupe(clientSnapshot_t* snap, clientSnapshot_t* oldSnap, qboolean restore);
void SV_ProcessPlayerEntities(clientSnapshot_t* snap, clientSnapshot_t* oldSnap, qboolean restore);
void SV_CheckMultiviewAutoRecord();
#endif

//
// sv_snapshot.c
//
void SV_AddServerCommand( client_t *client, const char *cmd, client_t *originalClient = NULL );
void SV_UpdateServerCommandsToClient( client_t *client, msg_t *msg, messageType_t msgType);
qboolean SV_UpdateServerCommandsToClient( client_t *client, msg_t *msg, qboolean allowPartial, messageType_t msgType);
void SV_WriteFrameToClient (client_t *client, msg_t *msg);
void SV_SendMessageToClient( msg_t *msg, client_t *client, qboolean fakeSend = qfalse, qboolean isSnapshot = qfalse, messageType_t msgType = MSG_ALL);
void SV_SendClientMessages( void );
void SV_SendClientSnapshot( client_t *client, qboolean dontSend=qfalse );
int SV_FindActiveClient();

//
// sv_game.c
//
int	SV_NumForGentity( sharedEntity_t *ent );
sharedEntity_t *SV_GentityNum( int num );
mvsharedEntity_t *MV_EntityNum( int num );
playerState_t *SV_GameClientNum( int num );
svEntity_t	*SV_SvEntityForGentity( sharedEntity_t *gEnt );
sharedEntity_t *SV_GEntityForSvEntity( svEntity_t *svEnt );
void		SV_InitGameProgs ( void );
void		SV_ShutdownGameProgs ( void );
void		SV_RestartGameProgs( void );
int			SV_inPVS (const vec3_t p1, const vec3_t p2);

qboolean SV_MVAPI_ControlFixes(int fixes);
qboolean SV_MVAPI_EnablePlayerSnapshots(qboolean enable);
qboolean SV_MVAPI_EnableSubmodelBypass(qboolean enable);

//
// sv_bot.c
//
void		SV_BotFrame( int time );
int			SV_BotAllocateClient(void);
void		SV_BotFreeClient( int clientNum );

void		SV_BotInitCvars(void);
int			SV_BotLibSetup( void );
int			SV_BotLibShutdown( void );
int			SV_BotGetSnapshotEntity( int client, int ent );
qboolean	SV_BotGetConsoleMessage( int client, char *buf, int size );

void *Bot_GetMemoryGame(int size);
void Bot_FreeMemoryGame(void *ptr);

int BotImport_DebugPolygonCreate(int color, int numPoints, const vec3_t *points);
void BotImport_DebugPolygonDelete(int id);

//============================================================
//
// high level object sorting to reduce interaction tests
//

void SV_ClearWorld (void);
// called after the world model has been loaded, before linking any entities

void SV_UnlinkEntity( sharedEntity_t *ent );
// call before removing an entity, and before trying to move one,
// so it doesn't clip against itself

void SV_LinkEntity( sharedEntity_t *ent );
// Needs to be called any time an entity changes origin, mins, maxs,
// or solid.  Automatically unlinks if needed.
// sets ent->v.absmin and ent->v.absmax
// sets ent->leafnums[] for pvs determination even if the entity
// is not solid


clipHandle_t SV_ClipHandleForEntity( const sharedEntity_t *ent );


void SV_SectorList_f( void );


int SV_AreaEntities( const vec3_t mins, const vec3_t maxs, int *entityList, int maxcount );
// fills in a table of entity numbers with entities that have bounding boxes
// that intersect the given area.  It is possible for a non-axial bmodel
// to be returned that doesn't actually intersect the area on an exact
// test.
// returns the number of pointers filled in
// The world entity is never returned in this list.


int SV_PointContents( const vec3_t p, int passEntityNum );
// returns the CONTENTS_* value from the world and all entities at the given point.
int SV_PointContentsHullFast(const vec3_t p); // CONTENTS_SOLID if hull hit, 0 otherwise.


void SV_Trace( trace_t *results, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int passEntityNum, int contentmask, qboolean capsule, int traceFlags, int useLod, traceCustomization_t* traceCustomization);
// mins and maxs are relative

// if the entire move stays in a solid volume, trace.allsolid will be set,
// trace.startsolid will be set, and trace.fraction will be 0

// if the starting point is in a solid, it will be allowed to move out
// to an open area

// passEntityNum is explicitly excluded from clipping checks (normally ENTITYNUM_NONE)


void SV_ClipToEntity( trace_t *trace, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end, int entityNum, int contentmask, qboolean capsule, traceCustomization_t* traceCustomization);
// clip to a specific entity

//
// sv_net_chan.c
//
void SV_Netchan_Transmit( client_t *client, msg_t *msg, qboolean fakeSend = qfalse);	//int length, const byte *data );
void SV_Netchan_TransmitNextFragment( netchan_t *chan );
qboolean SV_Netchan_Process( client_t *client, msg_t *msg );

extern std::vector<std::unique_ptr<userMessage_t>> userMessages[MAX_CLIENTS + GHOSTCLIENTS];
extern int userStoredUcmdCounts[MAX_CLIENTS + GHOSTCLIENTS];


#endif // SERVER_H_INC
