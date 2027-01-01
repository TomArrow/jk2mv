
#include "server.h"

#include <mv_setup.h>
#include "../qcommon/randombytes.h"

#include "../qcommon/q_shared.h"

#include <inttypes.h>
#include <ctime>

/*
Ghoul2 Insert Start
*/
#if !defined(TR_LOCAL_H)
	#include "../renderer/tr_local.h"
#endif

#ifdef G2_COLLISION_ENABLED
#if !defined (MINIHEAP_H_INC)
#include "../qcommon/MiniHeap.h"
#endif
#endif

#include "../qcommon/strip.h"
#include "../qcommon/vm_local.h"


qboolean SV_NeedResetTime() {
	if (sv.resetServerTime) {
		return (qboolean)(sv.resetServerTime == 1);
	}
	else if (mv_resetServerTime->integer == 1) {
		return (qboolean)(sv_gametype->integer != GT_TOURNAMENT);
	}
	else {
		return (qboolean)(mv_resetServerTime->integer == 2);
	}
}

/*
===============
SV_SetConfigstring

===============
*/
void SV_SetConfigstring (int index, const char *val) {
	int		len, i;
	int		maxChunkSize = MAX_STRING_CHARS - 24;
	client_t	*client;

	if ( index < 0 || index >= MAX_CONFIGSTRINGS ) {
		Com_Error (ERR_DROP, "SV_SetConfigstring: bad index %i", index);
	}

	if ( !val ) {
		val = "";
	}

	// don't bother broadcasting an update if no change
	if ( !strcmp( val, sv.configstrings[ index ] ) ) {
		return;
	}

	// change the string in sv
	Z_Free( (void *)sv.configstrings[index] );
	sv.configstrings[index] = CopyString( val );

	if (com_coolApi_supported_game->integer && index >= CS_PLAYERS && index < CS_PLAYERS + sv_maxclients->integer && svs.clients) {
		// just checking com_coolApi_supported_game->integer to make sure we are dealing with tommyternal game (lame i know)
		(svs.clients+(index- CS_PLAYERS))->mode = atoi(Info_ValueForKey(val,"mode"));
	}

	// send it to all the clients if we aren't
	// spawning a new server
	if ( sv.state == SS_GAME || sv.restarting ) {

		// send the data to all relevent clients
		for (i = 0, client = svs.clients; i < sv_maxclients->integer + GHOSTCLIENTS ; i++, client++) {
			if ( client->state < CS_PRIMED ) {
				continue;
			}
			// do not always send server info to all clients
			if ( index == CS_SERVERINFO && client->gentity && (client->gentity->r.svFlags & SVF_NOSERVERINFO) ) {
				continue;
			}

			len = (int)strlen( val );
			if( len >= maxChunkSize ) {
				int		sent = 0;
				int		remaining = len;
				char	*cmd;
				char	buf[MAX_STRING_CHARS];

				while (remaining > 0 ) {
					if ( sent == 0 ) {
						cmd = "bcs0";
					}
					else if( remaining < maxChunkSize ) {
						cmd = "bcs2";
					}
					else {
						cmd = "bcs1";
					}
					Q_strncpyz( buf, &val[sent], maxChunkSize );

					SV_SendServerCommand( client, "%s %i \"%s\"\n", cmd, index, buf );

					sent += (maxChunkSize - 1);
					remaining -= (maxChunkSize - 1);
				}
			} else {
				// standard cs, just send it
				SV_SendServerCommand( client, "cs %i \"%s\"\n", index, val );
			}
		}
	}
}



/*
===============
SV_GetConfigstring

===============
*/
void SV_GetConfigstring( int index, char *buffer, int bufferSize ) {
	if ( bufferSize < 1 ) {
		Com_Error( ERR_DROP, "SV_GetConfigstring: bufferSize == %i", bufferSize );
	}
	if ( index < 0 || index >= MAX_CONFIGSTRINGS ) {
		Com_Error (ERR_DROP, "SV_GetConfigstring: bad index %i", index);
	}
	if ( !sv.configstrings[index] ) {
		buffer[0] = 0;
		return;
	}

	Q_strncpyz( buffer, sv.configstrings[index], bufferSize );
}


/*
================
SV_AddConfigstring

================
*/
int SV_AddConfigstring (const char *name, int start, int max)
{
	int		i;

	if (!name || !name[0])
	{
		return 0;
	}

	if (name[0] == '/' || name[0] == '\\')
	{
#ifdef DEBUG
		Com_DPrintf( "WARNING: Leading slash on '%s'\n", name);
#endif
		name++;

		if (!name[0])
		{
			return 0;
		}
	}

	for (i=1 ; i < max ; i++)
	{
		if (sv.configstrings[start+i][0] == 0)
		{	// Didn't find it
			SV_SetConfigstring ((start+i), name);
			break;
		}
		else if (!Q_stricmp(sv.configstrings[start+i], name))
		{
			return i;
		}
	}

	return 0;

}

/*
===============
SV_SetUserinfo

===============
*/
void SV_SetUserinfo( int index, const char *val ) {
	if ( index < 0 || index >= sv_maxclients->integer ) {
		Com_Error (ERR_DROP, "SV_SetUserinfo: bad index %i", index);
	}

	if ( !val ) {
		val = "";
	}

	Q_strncpyz( svs.clients[index].userinfo, val, sizeof( svs.clients[ index ].userinfo ) );
	Q_strncpyz( svs.clients[index].name, Info_ValueForKey( val, "name" ), sizeof(svs.clients[index].name) );
}



/*
===============
SV_GetUserinfo

===============
*/
void SV_GetUserinfo( int index, char *buffer, int bufferSize ) {
	if ( bufferSize < 1 ) {
		Com_Error( ERR_DROP, "SV_GetUserinfo: bufferSize == %i", bufferSize );
	}
	if ( index < 0 || index >= sv_maxclients->integer ) {
		Com_Error (ERR_DROP, "SV_GetUserinfo: bad index %i", index);
	}
	Q_strncpyz( buffer, svs.clients[ index ].userinfo, bufferSize );
}


/*
================
SV_CreateBaseline

Entity baselines are used to compress non-delta messages
to the clients -- only the fields that differ from the
baseline will be transmitted
================
*/
void SV_CreateBaseline( void ) {
	sharedEntity_t *svent;
	int				entnum;

	for ( entnum = 0; entnum < sv.num_entities ; entnum++ ) {
		svent = SV_GentityNum(entnum);
		if (!svent->r.linked) {
			continue;
		}
		svent->s.number = entnum;

		//
		// take current state as baseline
		//
		sv.svEntities[entnum].baseline = svent->s;

#if _DEBUG
		static entityState_t nullState = { 0 };
		nullState.number = svent->s.number;
		int zerodiffs = CountByteDifferences((byte*)&nullState, (byte*)&svent->s, sizeof(entityState_t));
		if (zerodiffs <= 4) {
			Com_DPrintf("^3Entity %d baseline is all zeros\n", entnum);
		}
#endif
	}
}


/*
===============
SV_BoundMaxClients

===============
*/
void SV_BoundMaxClients( int minimum ) {
	// get the current maxclients value
	Cvar_Get( "sv_maxclients", "8", 0 );

	sv_maxclients->modified = qfalse;

	if ( sv_maxclients->integer < minimum ) {
		Cvar_Set( "sv_maxclients", va("%i", minimum) );
	} else if ( sv_maxclients->integer > MAX_CLIENTS ) {
		Cvar_Set( "sv_maxclients", va("%i", MAX_CLIENTS) );
	}
}

#ifdef USE_MULTIVIEW
/*
===============
SV_BoundMultiviewClients

===============
*/
void SV_BoundMultiviewClients( int minimum ) {
	// get the current maxclients value
	Cvar_Get( "sv_mvClients", "0", 0 );

	sv_mvClients->modified = qfalse;

	if (sv_mvClients->integer < minimum ) {
		Cvar_Set( "sv_mvClients", va("%i", minimum) );
	} else if (sv_mvClients->integer > sv_maxclients->integer ) {
		Cvar_Set( "sv_mvClients", va("%i", sv_maxclients->integer) );
	}
}
#endif

/*
===============
SV_BoundMaxClients

===============
*/
void SV_BoundSnapShotPacketEntitiesBackup( int minimumPacket, int minimumEntities ) {
	// get the current maxclients value
	Cvar_Get( "sv_snapShotEntitiesBackup", "64", 0 );

	sv_snapShotEntitiesBackup->modified = qfalse;

	if (sv_snapShotEntitiesBackup->integer < minimumEntities) {
		Cvar_Set( "sv_snapShotEntitiesBackup", va("%i", minimumEntities) );
	} else if (sv_snapShotEntitiesBackup->integer > 1024 ) {
		Cvar_Set( "sv_snapShotEntitiesBackup", va("%i", 1024) );
	}

	// get the current maxclients value
	Cvar_Get( "sv_snapShotPacketBackup", "64", 0 );

	sv_snapShotPacketBackup->modified = qfalse;

	if (sv_snapShotPacketBackup->integer < minimumPacket) {
		Cvar_Set( "sv_snapShotPacketBackup", va("%i", minimumPacket) );
	} else if (sv_snapShotPacketBackup->integer > 1024 ) {
		Cvar_Set( "sv_snapShotPacketBackup", va("%i", 1024) );
	}
}



#ifdef USE_MULTIVIEW
/*
===============
SV_ResetClientMultiview

Avoid issues from trying to delta from old frames that now have the psfs lost, since multiview code is a bit delicate rn.
===============
*/
void SV_ResetClientMultiview( void ) {
	int i,j;
	if (!svs.clients) {
		return;
	}

	client_t* cl = svs.clients;
	for (i = 0; i < sv_maxclients->integer+GHOSTCLIENTS; i++,cl++) {
		for (j = 0; j < PACKET_BACKUP; j++) {
			cl->frames[j].multiview = qfalse;
		}
	}
}

void SV_InitMultiviewFakeBot( qboolean pseudoReconnect ) {

	int clientNum = sv_maxclients->integer;
	client_t* cl = svs.clients + clientNum;

	SV_ClearClientDemoPreRecord(cl);
	SV_ClearClientDemoMeta(cl);

	if (pseudoReconnect) { // maybe we encountered some error condition. do an "as if" reconnect
		// Kill any download
		SV_CloseDownload(cl);
		if (cl->demo.demorecording) {
			SV_StopMVAutoRecordDemo();
		}
		Com_Memset(cl, 0, sizeof(*cl));
	}

	if (cl->isMultiviewRecorder) {
		// was already inited. but might have changed client slot.
	}
	else {
		cl->reliableAcknowledge = 0;
		cl->reliableSequence = 0;

		userMessages[clientNum].clear();
		userStoredUcmdCounts[clientNum] = 0;

		cl->state = CS_ACTIVE;
		cl->nextSnapshotTime = svs.time;
		cl->lastPacketTime = svs.time;
		cl->lastConnectTime = svs.time;

		cl->gamestateMessageNum = -1;
		cl->lastUserInfoChange = 0; //reset the delay
		cl->lastUserInfoCount = 0; //reset the count
		cl->gentity = NULL;

		cl->userinfoPostponed[0] = 0;
		cl->lastUserInfoCount = 0;

		cl->demo.isBot = qtrue;
		cl->netchan.remoteAddress.type = NA_BOT;

		cl->lastPacketTime = svs.time;
		cl->rate = 200000;
		cl->snaps = 1000;

		cl->multiview.protocol = MV_PROTOCOL_VERSION;
		cl->isMultiviewRecorder = qtrue;
		Q_strncpyz(cl->name,"mvRecorder",sizeof(cl->name));
	}
}

#endif

/*
===============
SV_Startup

Called when a host starts a map when it wasn't running
one before.  Successive map or map_restart commands will
NOT cause this to be called, unless the game is exited to
the menu system first.
===============
*/
void SV_Startup( void ) {
	if ( svs.initialized ) {
		Com_Error( ERR_FATAL, "SV_Startup: svs.initialized" );
	}
	SV_BoundMaxClients( 1 );
#ifdef USE_MULTIVIEW
	SV_BoundMultiviewClients( 0 );
#endif
	SV_BoundSnapShotPacketEntitiesBackup( 1, 1 );

	int maxClientCount = sv_maxclients->integer + GHOSTCLIENTS;
	svs.clients = (struct client_s *)Z_Malloc (sizeof(client_t) * maxClientCount, TAG_CLIENTS, qtrue );
	if ( com_dedicated->integer ) {
		svs.numSnapshotEntities = (int64_t)maxClientCount * sv_snapShotPacketBackup->integer * sv_snapShotEntitiesBackup->integer;
#ifdef USE_MULTIVIEW
		svs.numSnapshotPSF = (int64_t)sv_mvClients->integer * sv_snapShotPacketBackup->integer * sv_maxclients->integer;
#endif
		Cvar_Set( "r_ghoul2animsmooth", "0");
		Cvar_Set( "r_ghoul2unsqashaftersmooth", "0");

	} else {
		// we don't need nearly as many when playing locally
		svs.numSnapshotEntities = (int64_t)maxClientCount * 4 * sv_snapShotEntitiesBackup->integer;
#ifdef USE_MULTIVIEW
		svs.numSnapshotPSF = (int64_t)sv_mvClients->integer * 4 * sv_maxclients->integer;
#endif
	}

#ifdef USE_MULTIVIEW
	// reserve 2 additional frames for recorder slot
	svs.numSnapshotPSF += 2 * (int64_t)sv_maxclients->integer;

	SV_InitMultiviewFakeBot(qfalse);
#endif

	for (int i = 0; i < MAX_CLIENTS+GHOSTCLIENTS; i++) {
		userMessages[i].clear();
		userStoredUcmdCounts[i] = 0;
	}

	svs.initialized = qtrue;

	Cvar_Set( "sv_running", "1" );

}

/*
==================
SV_ChangeMaxClients
==================
*/
void SV_ChangeMaxClients( void ) {
	int		oldMaxClients, oldPacketBackup, oldEntityBackup;
	int		i;
	client_t	*oldClients;
	int		count;
#ifdef USE_MULTIVIEW
	int		oldMultiviewClients;
	int		countMultiviewClients;
	countMultiviewClients = 0;
#endif

	// get the highest client number in use
	count = 0; 
	for ( i = 0 ; i < sv_maxclients->integer ; i++ ) {
		if ( svs.clients[i].state >= CS_CONNECTED ) {
			if (i > count)
				count = i;
#ifdef USE_MULTIVIEW
			if( svs.clients[i].multiview.protocol > 0 )
				countMultiviewClients++;
#endif
		}
	}
	count++;
	count += GHOSTCLIENTS;

	oldMaxClients = sv_maxclients->integer;
	oldPacketBackup = sv_snapShotPacketBackup->integer;
	oldEntityBackup = sv_snapShotEntitiesBackup->integer;
	// never go below the highest client number in use
	SV_BoundMaxClients( count );
	SV_BoundSnapShotPacketEntitiesBackup( 1, 1 );
	// if still the same
#ifdef USE_MULTIVIEW
	oldMultiviewClients = sv_mvClients->integer;
	SV_BoundMultiviewClients(countMultiviewClients);
	if ( sv_maxclients->integer == oldMaxClients && oldPacketBackup == sv_snapShotPacketBackup->integer && oldEntityBackup == sv_snapShotEntitiesBackup->integer && oldMultiviewClients == sv_mvClients->integer) {
#else
	if ( sv_maxclients->integer == oldMaxClients && oldPacketBackup == sv_snapShotPacketBackup->integer && oldEntityBackup == sv_snapShotEntitiesBackup->integer ) {
#endif
		return;
	}

	oldClients = (struct client_s *)Hunk_AllocateTempMemory( count * sizeof(client_t) );
	// copy the clients to hunk memory
	for ( i = 0 ; i < count ; i++ ) {
		int clNum = i;
#ifdef USE_MULTIVIEW
		if (GHOSTCLIENTS && i == count - 1) {
			clNum = oldMaxClients;
			userMessages[clNum].clear();
			userStoredUcmdCounts[clNum] = 0;
			SV_ClearClientDemoMeta(&svs.clients[clNum]);
			SV_ClearClientDemoPreRecord(&svs.clients[clNum]);
		}
#endif
		if ( svs.clients[clNum].state >= CS_CONNECTED ) {
			oldClients[i] = svs.clients[clNum];
		}
		else {
			Com_Memset(&oldClients[i], 0, sizeof(client_t));
			userMessages[clNum].clear();
			userStoredUcmdCounts[clNum] = 0;
		}
	}

	// free old clients arrays
	Z_Free( svs.clients );

	// allocate new clients
	int maxClientCount = sv_maxclients->integer + GHOSTCLIENTS;
	svs.clients = (struct client_s *)Z_Malloc ( maxClientCount * sizeof(client_t), TAG_CLIENTS, qtrue );
	Com_Memset( svs.clients, 0, maxClientCount * sizeof(client_t) );

	// copy the clients over
	for ( i = 0 ; i < count ; i++ ) {
		int clNum = i;
#ifdef USE_MULTIVIEW
		if (GHOSTCLIENTS && i == count - 1) {
			clNum = sv_maxclients->integer;
		}
#endif
		if ( oldClients[i].state >= CS_CONNECTED ) {
			svs.clients[clNum] = oldClients[i];
		}
	}

	// free the old clients on the hunk
	Hunk_FreeTempMemory( oldClients );

	// allocate new snapshot entities
	if ( com_dedicated->integer ) {
		svs.numSnapshotEntities = (int64_t)sv_maxclients->integer * sv_snapShotPacketBackup->integer * sv_snapShotEntitiesBackup->integer;
#ifdef USE_MULTIVIEW
		svs.numSnapshotPSF = (int64_t)sv_mvClients->integer * sv_snapShotPacketBackup->integer * sv_maxclients->integer;
#endif
	} else {
		// we don't need nearly as many when playing locally
		svs.numSnapshotEntities = (int64_t)sv_maxclients->integer * 4 * sv_snapShotEntitiesBackup->integer;
#ifdef USE_MULTIVIEW
		svs.numSnapshotPSF = (int64_t)sv_mvClients->integer * 4 * sv_maxclients->integer;
#endif
	}

#ifdef USE_MULTIVIEW
	// reserve 2 additional frames for recorder slot
	svs.numSnapshotPSF += 2 * (int64_t)sv_maxclients->integer;

	SV_InitMultiviewFakeBot(qfalse);
#endif
}

/*
================
SV_ClearServer
================
*/
void SV_ClearServer(void) {
	int i;

	for ( i = 0 ; i < MAX_CONFIGSTRINGS ; i++ ) {
		if ( sv.configstrings[i] ) {
			Z_Free( (void *)sv.configstrings[i] );
		}
	}

//	CM_ClearMap();

	Com_Memset (&sv, 0, sizeof(sv));
}

/*
================
SV_TouchCGame

Touch the cgame.vm and ui.qvm so that a client can load it if it's in a seperate pk3
================
*/
void SV_TouchCGame(void) {
	fileHandle_t	f;

	FS_FOpenFileRead( "vm/cgame.qvm", &f, qfalse );
	if ( f ) {
		FS_FCloseFile( f );
	}

	FS_FOpenFileRead( "vm/ui.qvm", &f, qfalse);
	if (f) {
		FS_FCloseFile(f);
	}
}

void SV_SendMapChange(void)
{
	int		i;

	if (svs.clients)
	{
		for (i=0 ; i<sv_maxclients->integer+GHOSTCLIENTS ; i++)
		{
			if (svs.clients[i].state >= CS_CONNECTED)
			{
				if ( svs.clients[i].netchan.remoteAddress.type != NA_BOT 
#ifdef SVDEMO
					|| svs.clients[i].demo.demorecording
					|| sv_demoPreRecord->integer
#endif
					)
				{
					SV_SendClientMapChange( &svs.clients[i] ) ;
				}
			}
		}
	}
}

void R_SVModelInit();

extern void SV_SendClientGameState(client_t* client);

/*
================
SV_SpawnServer

Change the server to a new map, taking all connected
clients along with it.
This is NOT called for map_restart
================
*/
#ifdef G2_COLLISION_ENABLED
extern CMiniHeap *G2VertSpaceServer;
#define G2_VERT_SPACE_SERVER_SIZE 256
#endif

extern void RE_RegisterMedia_LevelLoadBegin(const char *psMapName, ForceReload_e eForceReload);
void SV_SpawnServer( char *server, qboolean killBots, ForceReload_e eForceReload ) {
	int			i;
	int			checksum;
	qboolean	isBot;
	char		systemInfo[16384];
	const char	*p;
	qboolean	resetTime;
	unsigned int	randomseed;

#ifdef SVDEMO
	SV_StopAutoRecordDemos();
#endif

	Com_Printf("------ Server Initialization ------\n");
	Com_Printf("Server: %s\n", server);

	SV_SendMapChange();

	RE_RegisterMedia_LevelLoadBegin(server, eForceReload);

	// shut down the existing game if it is running
	SV_ShutdownGameProgs();

/*
Ghoul2 Insert Start
*/
 	// de allocate the snapshot entities
	if (svs.snapshotEntities)
	{
		delete[] svs.snapshotEntities;
		svs.snapshotEntities = NULL;
	}
#ifdef USE_MULTIVIEW
	if (svs.snapshotPSF)
	{
		delete[] svs.snapshotPSF;
		svs.snapshotPSF = NULL;
	}
	SV_ResetClientMultiview();
#endif
/*
Ghoul2 Insert End
*/

	SV_SendMapChange();

	// if not running a dedicated server CL_MapLoading will connect the client to the server
	// also print some status stuff
	CL_MapLoading();

#ifndef DEDICATED
	// make sure all the client stuff is unloaded
	CL_ShutdownAll();
#endif

	CM_ClearMap();

	// clear the whole hunk because we're (re)loading the server
	Hunk_Clear();

/*
Ghoul2 Insert Start
*/
	// clear out those shaders, images and Models as long as this
	// isnt a dedicated server.
	if ( !com_dedicated->integer )
	{
#ifndef DEDICATED
		R_InitImages();

		R_InitShaders();

		R_ModelInit();
#endif
	}
	else
	{
		R_SVModelInit();

#ifdef G2_COLLISION_ENABLED
		if (!G2VertSpaceServer)
		{
			G2VertSpaceServer = new CMiniHeap(G2_VERT_SPACE_SERVER_SIZE * 1024);
		}
#endif
	}

	SV_SendMapChange();

	// init client structures and svs.numSnapshotEntities
	if ( !Cvar_VariableValue("sv_running") ) {
		SV_Startup();
	} else {
		// check for maxclients change
#ifdef USE_MULTIVIEW
		if ( sv_maxclients->modified || sv_snapShotEntitiesBackup->modified || sv_snapShotPacketBackup->modified || sv_mvClients->modified ) {
#else
		if ( sv_maxclients->modified || sv_snapShotEntitiesBackup->modified || sv_snapShotPacketBackup->modified ) {
#endif
			SV_ChangeMaxClients();
		}
	}

	SV_SendMapChange();

	// clear pak references
	FS_ClearPakReferences(0);

/*
Ghoul2 Insert Start
*/
	// allocate the snapshot entities on the hunk
//	svs.snapshotEntities = (struct entityState_s *)Hunk_Alloc( sizeof(entityState_t)*svs.numSnapshotEntities, h_high );
#if _DEBUG
	svs.nextSnapshotEntities = (int64_t)UINT32_MAX - (int64_t)svs.numSnapshotEntities * 10; //0x7FFFFFFE - svs.numSnapshotEntities * 10;
#else
	svs.nextSnapshotEntities = 0;
#endif

	// allocate the snapshot entities
	svs.snapshotEntities = new entityState_s[svs.numSnapshotEntities];
	// we CAN afford to do this here, since we know the STL vectors in Ghoul2 are empty
	memset(svs.snapshotEntities, 0, sizeof(entityState_t)*svs.numSnapshotEntities);

#ifdef USE_MULTIVIEW
	// allocate the multiview snapshot playerstate frames
	svs.nextSnapshotPSF = 0;
	svs.snapshotPSF = new psFrame_t[svs.numSnapshotPSF];
	memset(svs.snapshotPSF, 0, sizeof(psFrame_t) * svs.numSnapshotPSF);
	SV_ResetClientMultiview();
#endif

/*
Ghoul2 Insert End
*/

	// toggle the server bit so clients can detect that a
	// server has changed
	svs.snapFlagServerBit ^= SNAPFLAG_SERVERCOUNT;

	// set nextmap to the same map, but it may be overriden
	// by the game startup or another console command
	Cvar_Set( "nextmap", "map_restart 0");
//	Cvar_Set( "nextmap", va("map %s", server) );

	for (i = 0; i < sv_maxclients->integer+GHOSTCLIENTS; i++) {
		// save when the server started for each client already connected
		if (svs.clients[i].state >= CS_CONNECTED) {
			svs.clients[i].oldServerTime = sv.time;
		}
	}

	// close all filehandles before FS_Restart
	for (i = 0; i < sv_maxclients->integer+GHOSTCLIENTS; i++) {
		SV_CloseDownload( &svs.clients[i] );
	}

	// check sv.resetServerTime before clearing sv struct
	resetTime = SV_NeedResetTime();

	// wipe the entire per-level structure
	SV_ClearServer();
	for ( i = 0 ; i < MAX_CONFIGSTRINGS ; i++ ) {
		sv.configstrings[i] = CopyString("");
	}

	if (!resetTime) {
		if (svs.time > 0x70000000) {
			// i turned svs.time into int64_t
			// but not every mod or setting supporots resetting sv.time on map changes
			// if this should change at an unlucky time at runtime (unlikely but possible)
			// the assignment could cause a wrap and we wouldn't notice because the wrap could
			// cause sv.time to be in a safe zone again, but on a totally wrong value
			sv.svsTimeWrapped = qtrue;
		}
		else {
			// Keep old game module time as original engine did
			sv.time = svs.time;
		}
	}

	// decide which serverversion to host
	mv_serverversion = Cvar_Get("mv_serverversion", "1.02", CVAR_ARCHIVE | CVAR_LATCH | CVAR_GLOBAL);
	if (FS_AllPath_Base_FileExists("assets5.pk3") && (!strcmp(mv_serverversion->string, "auto") || !strcmp(mv_serverversion->string, "1.04"))) {
		Com_Printf("serverversion set to 1.04\n");
		MV_SetCurrentGameversion(VERSION_1_04);
	}
	else if (FS_AllPath_Base_FileExists("assets2.pk3") && (!strcmp(mv_serverversion->string, "auto") || !strcmp(mv_serverversion->string, "1.03"))) {
		Com_Printf("serverversion set to 1.03\n");
		MV_SetCurrentGameversion(VERSION_1_03);
	} else {
		Com_Printf("serverversion set to 1.02\n");
		MV_SetCurrentGameversion(VERSION_1_02);
	}

	Cvar_Set("protocol", va("%i", MV_GetCurrentProtocol()));

	// make sure we are not paused
	Cvar_Set("cl_paused", "0");

	// get a new checksum feed and restart the file system
	randomseed = 0;
	if (sv_trueRandomSeed->integer == 2 || sv_trueRandomSeed->integer && (!gvm || gvm->dllHandle)) {
		// let's get a TRULY random randomseed shall we? 
		if (randombytes(&randomseed, 4)) {
			// guess it failed. fall back to this.
			randomseed = Com_Milliseconds();
		}
	}
	else {
		randomseed = Com_Milliseconds();
	}
	srand(randomseed);
	sv.checksumFeed = ( ((int) rand() << 16) ^ rand() ) ^ Com_Milliseconds();

	FS_PureServerSetReferencedPaks("", "");
	FS_Restart( sv.checksumFeed, qfalse);

	CM_LoadMap( va("maps/%s.bsp", server), qfalse, &checksum );

	SV_SendMapChange();

	// set serverinfo visible name
	Cvar_Set( "mapname", server );

	Cvar_Set( "sv_mapChecksum", va("%i",checksum) );

	// serverid should be different each time
	sv.serverId = com_frameTime;
	sv.restartedServerId = sv.serverId;
	Cvar_Set( "sv_serverid", va("%i", sv.serverId ) );
	Cvar_Set( "sv_gameStartUnixTime", va("%" INT64PRINTF, (int64_t)std::time(nullptr)) );

	// make a random id for this server to avoid recursion with badly configured cross-server commands.
	if (randombytes(&serverUniqueCrossServerCommandsId, 4)) {
		// guess it failed. fall back to this.
		serverUniqueCrossServerCommandsId = sv.serverId;
	}
	Cvar_Set("sv_serverUniqueCrossServerCommandsId", va("%i", serverUniqueCrossServerCommandsId));

#ifdef SVDEMO
	time(&sv.realMapTimeStarted);
	sv.demosPruned = qfalse;
#endif

	// media configstring setting should be done during
	// the loading stage, so connected clients don't have
	// to load during actual gameplay
	sv.state = SS_LOADING;

	// load and spawn all other entities
	SV_InitGameProgs();

	// If the game module didn't announce it can handle it we want to abort now
	if ( CM_NumInlineModels() > MAX_SUBMODELS && !sv.submodelBypass ) {
		Com_Error( ERR_DROP, "MAX_SUBMODELS exceeded (game module doesn't support submodel bypass)" );
	}

	// don't allow a map_restart if game is modified
	sv_gametype->modified = qfalse;

	// run a few frames to allow everything to settle
	for ( i = 0 ;i < 3 ; i++ ) {
		VM_Call( gvm, GAME_RUN_FRAME, sv.time, 0 );
		SV_BotFrame( sv.time );
		sv.time += 100;
		svs.time += 100;
	}

	// create a baseline for more efficient communications
	SV_CreateBaseline ();

	for (i=0 ; i<sv_maxclients->integer+GHOSTCLIENTS ; i++) {
		// send the new gamestate to all connected clients
		if (svs.clients[i].state >= CS_CONNECTED) {
			const char	*denied;

			if ( svs.clients[i].netchan.remoteAddress.type == NA_BOT ) {
				if ( killBots ) {
#ifdef USE_MULTIVIEW
					if(!svs.clients[i].isMultiviewRecorder){
#endif
					SV_DropClient( &svs.clients[i], "" );
#ifdef USE_MULTIVIEW
					}
#endif
					continue;
				}
				isBot = qtrue;
			}
			else {
				isBot = qfalse;
			}

			// connect the client again
#ifdef USE_MULTIVIEW
			denied = svs.clients[i].isMultiviewRecorder ? NULL : (const char *)VM_ExplicitArgString( gvm, VM_Call( gvm, GAME_CLIENT_CONNECT, i, qfalse, isBot ) );	// firstTime = qfalse
#else
			denied = (const char *)VM_ExplicitArgString( gvm, VM_Call( gvm, GAME_CLIENT_CONNECT, i, qfalse, isBot ) );	// firstTime = qfalse
#endif
			if ( denied ) {
				// this generally shouldn't happen, because the client
				// was connected before the level change
				SV_DropClient( &svs.clients[i], denied );
			} else {
				if( !isBot ) {
					// when we get the next packet from a connected client,
					// the new gamestate will be sent
					svs.clients[i].state = CS_CONNECTED;
				}
				else {
					client_t		*client;
					sharedEntity_t	*ent;

					client = &svs.clients[i];
					client->state = CS_ACTIVE;

#ifdef USE_MULTIVIEW
					if(!client->isMultiviewRecorder){
#endif
					ent = SV_GentityNum( i );
					ent->s.number = i;
					client->gentity = ent;
#ifdef USE_MULTIVIEW
					}
#endif

					client->deltaMessage = -1;
					client->deltaMessageWarning = 0;
					client->nextSnapshotTime = svs.time;	// generate a snapshot immediately
#ifdef USE_MULTIVIEW
					if (!client->isMultiviewRecorder) {
#endif
					VM_Call( gvm, GAME_CLIENT_BEGIN, i );
#ifdef USE_MULTIVIEW
					}
#endif

				}
			}
		}
	}

	// run another frame to allow things to look at all the players
	VM_Call( gvm, GAME_RUN_FRAME, sv.time, 0 );
	SV_BotFrame( sv.time );
	sv.time += 100;
	svs.time += 100;

	svs.hibernation.disableUntil = svs.time + 10000;

	// if a dedicated server we need to touch the cgame and ui because it could be in a
	// seperate pk3 file and the client will need to load the latest cgame.qvm
	if (com_dedicated->integer) {
		SV_TouchCGame();
	}

	if ( sv_pure->integer ) {
		// the server sends these to the clients so they will only
		// load pk3s also loaded at the server
		p = FS_LoadedPakChecksums();
		Cvar_Set( "sv_paks", p );
		if (strlen(p) == 0) {
			Com_Printf( "WARNING: sv_pure set but no PK3 files loaded\n" );
		}
		p = FS_LoadedPakNames();
		Cvar_Set( "sv_pakNames", p );
	}
	else {
		Cvar_Set( "sv_paks", "" );
		Cvar_Set( "sv_pakNames", "" );
	}
	// the server sends these to the clients so they can figure
	// out which pk3s should be auto-downloaded
	p = FS_ReferencedPakChecksums();
	Cvar_Set( "sv_referencedPaks", p );
	p = FS_ReferencedPakNames();
	Cvar_Set( "sv_referencedPakNames", p );

	// save systeminfo and serverinfo strings
	Q_strncpyz( systemInfo, Cvar_InfoString_Big( CVAR_SYSTEMINFO ), sizeof( systemInfo ) );
	Info_SetValueForKey_Big(systemInfo,"ui_singlePlayerActive","[oldclient]"); // let's do a public service and check the client for being very old by trying to set something we shouldn't be able to set. and if we detect it succeeding, we warn the user. ("ui_singlePlayerActive" is a CVAR_USERINFO we get sent, but it doesn't rly affect anything in jk2mp as long as it evaluates to 0/not "1", plus, it doesn't get archived/persisted)
	cvar_modifiedFlags &= ~CVAR_SYSTEMINFO;
	SV_SetConfigstring( CS_SYSTEMINFO, systemInfo );

	SV_SetConfigstring( CS_SERVERINFO, Cvar_InfoString( CVAR_SERVERINFO ) );
	cvar_modifiedFlags &= ~CVAR_SERVERINFO;

	// any media configstring setting now should issue a warning
	// and any configstring changes should be reliably transmitted
	// to all clients
	sv.state = SS_GAME;

	// send a heartbeat now so the master will get up to date info
	SV_Heartbeat_f();

	Hunk_SetMark();

#ifdef SVDEMO
	for (client_t* client = svs.clients; client - svs.clients < sv_maxclients->integer+GHOSTCLIENTS; client++) {
		// bots will not request gamestate, so it must be manually sent
		// cannot do this above where it says it will because mapname is not set at that time
		if (client->netchan.remoteAddress.type == NA_BOT && (client->demo.demorecording || sv_demoPreRecord->integer)) {
			SV_SendClientGameState(client);
		}
	}

	SV_ClearAllDemoPreRecord();
	SV_BeginAutoRecordDemos();
#endif

	/* MrE: 2000-09-13: now called in CL_DownloadsComplete
	// don't call when running dedicated
	if ( !com_dedicated->integer ) {
		// note that this is called after setting the hunk mark with Hunk_SetMark
		CL_StartHunkUsers();
	}
	*/

	if (!mv_httpdownloads || mv_httpdownloads->modified || mv_httpserverport->modified) {
		NET_HTTP_StopServer();
	}

	// here because latched
	mv_httpdownloads = Cvar_Get("mv_httpdownloads", "0", CVAR_SERVERINFO | CVAR_ARCHIVE | CVAR_LATCH);
	mv_httpserverport = Cvar_Get("mv_httpserverport", "0", CVAR_ARCHIVE | CVAR_LATCH);

	if (mv_httpdownloads->integer) {
		if (!Q_stricmpn(mv_httpserverport->string, "http://", strlen("http://"))) {
			Com_Printf("HTTP Downloads: redirecting to %s\n", mv_httpserverport->string);
		} else {
			sv.http_port = NET_HTTP_StartServer(mv_httpserverport->integer);
			// allow connected clients to use HTTP server
			for (i = 0; i < sv_maxclients->integer; i++) {
				if (svs.clients[i].state >= CS_CONNECTED) {
					NET_HTTP_AllowClient(i, svs.clients[i].netchan.remoteAddress);
				}
			}
		}
	}

	SVC_LoadWhitelist();

	Com_Printf ("-----------------------------------\n");
}


/*
===============
SV_Init

Only called at main exe startup, not for each game
===============
*/
void SV_BotInitBotLib(void);

void SV_Init (void) {

	SV_AddOperatorCommands ();

	Cvar_Get("JK2MV", JK2MV_VERSION, CVAR_SERVERINFO | CVAR_ROM);

	mv_serverversion = Cvar_Get("mv_serverversion", "1.02", CVAR_ARCHIVE | CVAR_LATCH);

	mv_fixnamecrash = Cvar_Get("mv_fixnamecrash", "1", CVAR_ARCHIVE);
	mv_fixforcecrash = Cvar_Get("mv_fixforcecrash", "1", CVAR_ARCHIVE);
	mv_fixgalaking = Cvar_Get("mv_fixgalaking", "1", CVAR_ARCHIVE);
	mv_fixbrokenmodels = Cvar_Get("mv_fixbrokenmodels", "1", CVAR_ARCHIVE);
	mv_fixturretcrash = Cvar_Get("mv_fixturretcrash", "1", CVAR_ARCHIVE);
	mv_blockchargejump = Cvar_Get("mv_blockchargejump", "1", CVAR_ARCHIVE);
	mv_blockspeedhack = Cvar_Get("mv_blockspeedhack", "1", CVAR_ARCHIVE);
	mv_fixsaberstealing = Cvar_Get("mv_fixsaberstealing", "1", CVAR_ARCHIVE);
	mv_fixplayerghosting = Cvar_Get("mv_fixplayerghosting", "1", CVAR_ARCHIVE);

	mv_resetServerTime = Cvar_Get("mv_resetServerTime", "1", CVAR_ARCHIVE);

	// serverinfo vars
	Cvar_Get ("dmflags", "0", CVAR_SERVERINFO);
	Cvar_Get ("fraglimit", "20", CVAR_SERVERINFO);
	Cvar_Get ("timelimit", "0", CVAR_SERVERINFO);

	// Get these to establish them and to make sure they have a default before the menus decide to stomp them.
	Cvar_Get ("g_maxHolocronCarry", "3", CVAR_SERVERINFO);
	Cvar_Get ("g_privateDuel", "1", CVAR_SERVERINFO );
	Cvar_Get ("g_saberLocking", "1", CVAR_SERVERINFO );
	Cvar_Get ("g_maxForceRank", "500", CVAR_SERVERINFO );
	Cvar_Get ("duel_fraglimit", "10", CVAR_SERVERINFO);
	Cvar_Get ("g_forceBasedTeams", "0", CVAR_SERVERINFO);
	Cvar_Get ("g_duelWeaponDisable", "1", CVAR_SERVERINFO);

	sv_gametype = Cvar_Get ("g_gametype", "0", CVAR_SERVERINFO | CVAR_LATCH );
	sv_needpass = Cvar_Get ("g_needpass", "0", CVAR_SERVERINFO | CVAR_ROM );
	Cvar_Get ("sv_keywords", "", CVAR_SERVERINFO);
	sv_mapname = Cvar_Get ("mapname", "nomap", CVAR_SERVERINFO | CVAR_ROM);

#ifdef USE_MULTIVIEW
	sv_mvClients = Cvar_Get("sv_mvClients", "0", CVAR_ARCHIVE | CVAR_LATCH);
	sv_mvPassword = Cvar_Get("sv_mvPassword", "", CVAR_ARCHIVE);
	sv_mvNonDeltaInterval = Cvar_Get("sv_mvNonDeltaInterval", "60", CVAR_ARCHIVE);
	sv_mvAutoRecord = Cvar_Get("sv_mvAutoRecord", "0", CVAR_ARCHIVE);
	sv_mvAutoRecordUcmds = Cvar_Get("sv_mvAutoRecordUcmds", "0", CVAR_ARCHIVE); // record the ucmd sendback for each client in the mv demo. 1 = only for ingame clients. 2 = for spectators too. ignores afk players.
	sv_mvAutoRecordUcmdBufferLimit = Cvar_Get("sv_mvAutoRecordUcmdBufferLimit", "256", CVAR_ARCHIVE); // record the ucmd sendback for each client in the mv demo. 1 = only for ingame clients. 2 = for spectators too. ignores afk players.
	sv_mvAutoRecordSnaps = Cvar_Get("sv_mvAutoRecordSnaps", "1000", CVAR_ARCHIVE);
	sv_mvAutoRecordMinActiveClients = Cvar_Get("sv_mvAutoRecordMinActiveClients", "1", CVAR_ARCHIVE);
	sv_mvAutoRecordAfkStopDelay = Cvar_Get("sv_mvAutoRecordAfkStopDelay", "600", CVAR_ARCHIVE);
#ifdef _DEBUG
	sv_mvMaxVersion = Cvar_Get("sv_mvMaxVersion", QUOTEME(MV_PROTOCOL_VERSION), CVAR_TEMP);
#else
	sv_mvMaxVersion = Cvar_Get("sv_mvMaxVersion", QUOTEME(MV_PROTOCOL_VERSION), CVAR_ROM | CVAR_INTERNAL);
#endif
#endif

	sv_privateClients = Cvar_Get ("sv_privateClients", "0", CVAR_SERVERINFO);
	sv_hostname = Cvar_Get ("sv_hostname", "noname", CVAR_SERVERINFO | CVAR_ARCHIVE );
	sv_maxclients = Cvar_Get ("sv_maxclients", "8", CVAR_SERVERINFO | CVAR_LATCH);
	sv_minSnaps = Cvar_Get("sv_minSnaps", "100", CVAR_ARCHIVE);                        // jk2ded hardcoded min: 1
	sv_minSnapsSpec = Cvar_Get("sv_minSnapsSpec", "1", CVAR_ARCHIVE);                // allow spectators more leeway
	sv_maxSnaps = Cvar_Get("sv_maxSnaps", "1000", CVAR_ARCHIVE);                       // jk2ded hardcoded max: 30
	sv_enforceSnaps = Cvar_Get("sv_enforceSnaps", "0", CVAR_ARCHIVE);                // 0: users choice (limited by min/max snaps); 1: sv_fps (limited by min/max snaps)	
	sv_enforceSnapsDebug = Cvar_Get("sv_enforceSnapsDebug", "0", CVAR_ARCHIVE);      // 0: normal behavior; 1: generate snapshots and messages on EVERY server frame, but dont actually send them unless limit allows
	sv_minRate = Cvar_Get("sv_minRate", "25000", CVAR_ARCHIVE | CVAR_SERVERINFO );    // jk2ded hardcoded min: 1000
	sv_maxRate = Cvar_Get ("sv_maxRate", "90000", CVAR_ARCHIVE | CVAR_SERVERINFO );  // jk2ded hardcoded max: 90000
	sv_maxOOBRate = Cvar_Get ("sv_maxOOBRate", "20", CVAR_ARCHIVE | CVAR_GLOBAL );
	sv_minPing = Cvar_Get ("sv_minPing", "0", CVAR_ARCHIVE | CVAR_SERVERINFO );
	sv_maxPing = Cvar_Get ("sv_maxPing", "0", CVAR_ARCHIVE | CVAR_SERVERINFO );
	sv_floodProtect = Cvar_Get ("sv_floodProtect", "3", CVAR_ARCHIVE | CVAR_SERVERINFO );
	sv_floodProtectSaveposRespos = Cvar_Get ("sv_floodProtectSaveposRespos", "20", CVAR_ARCHIVE | CVAR_SERVERINFO );
	sv_allowAnonymous = Cvar_Get ("sv_allowAnonymous", "0", CVAR_SERVERINFO);

	// systeminfo
	Cvar_Get ("sv_cheats", "0", CVAR_SYSTEMINFO | CVAR_ROM );
	sv_serverid = Cvar_Get ("sv_serverid", "0", CVAR_SYSTEMINFO | CVAR_ROM );
	sv_gameStartUnixTime = Cvar_Get ("sv_gameStartUnixTime", "0", CVAR_SYSTEMINFO | CVAR_ROM );
#ifndef DLL_ONLY // bk010216 - for DLL-only servers
	sv_pure = Cvar_Get ("sv_pure", "0", CVAR_SYSTEMINFO );
#else
	sv_pure = Cvar_Get ("sv_pure", "0", CVAR_SYSTEMINFO | CVAR_INIT | CVAR_ROM );
#endif
	Cvar_Get ("sv_paks", "", CVAR_SYSTEMINFO | CVAR_ROM );
	Cvar_Get ("sv_pakNames", "", CVAR_SYSTEMINFO | CVAR_ROM );
	Cvar_Get ("sv_referencedPaks", "", CVAR_SYSTEMINFO | CVAR_ROM );
	Cvar_Get ("sv_referencedPakNames", "", CVAR_SYSTEMINFO | CVAR_ROM );

	// The mv_cs_remaps systeminfo cvar can be used by game module mods to
	// announce the index of the configstring used for mvremaps. Registering the
	// cvar here is not actually required. We just register it here to ensure
	// the right flags are set on it.
	Cvar_Get ("mv_cs_remaps", "", CVAR_SYSTEMINFO | CVAR_ROM | CVAR_INTERNAL );

	// server vars
	sv_rconPassword = Cvar_Get ("rconPassword", "", CVAR_TEMP );
	sv_privatePassword = Cvar_Get ("sv_privatePassword", "", CVAR_TEMP );
	sv_rconUser = Cvar_Get ("rconUser", "", CVAR_TEMP | CVAR_ROM | CVAR_NORESTART | CVAR_INTERNAL | CVAR_VM_NOWRITE);
	sv_fps = Cvar_Get ("sv_fps", "100", CVAR_ARCHIVE | CVAR_SERVERINFO);
	sv_gameFps = Cvar_Get ("sv_gameFps", "0", CVAR_ARCHIVE | CVAR_SERVERINFO);
	sv_gameFpsAllowIrregular = Cvar_Get ("sv_gameFpsAllowIrregular", "0", CVAR_ARCHIVE | CVAR_SERVERINFO);
	sv_gameFpsSpecFix = Cvar_Get ("sv_gameFpsSpecFix", "3", CVAR_ARCHIVE | CVAR_SERVERINFO);
	//sv_botFps = Cvar_Get ("sv_botFps", "0", CVAR_ARCHIVE | CVAR_SERVERINFO);
	//sv_botFpsAllowIrregular = Cvar_Get ("sv_botFpsAllowIrregular", "0", CVAR_ARCHIVE | CVAR_SERVERINFO);
	sv_timeout = Cvar_Get ("sv_timeout", "200", CVAR_TEMP );
	sv_trueRandomSeed = Cvar_Get ("sv_trueRandomSeed", "1", CVAR_ARCHIVE );
	sv_zombietime = Cvar_Get ("sv_zombietime", "2", CVAR_TEMP );
	Cvar_Get ("nextmap", "", CVAR_TEMP );

	sv_allowDownload = Cvar_Get ("sv_allowDownload", "0", CVAR_SERVERINFO);
	sv_master[0] = Cvar_Get("sv_master1", "masterjk2.ravensoft.com", CVAR_ROM);
	Cvar_Set("sv_master1", "masterjk2.ravensoft.com");
	sv_master[1] = Cvar_Get("sv_master2", "master.jk2mv.org", CVAR_ROM); // multimaster
	Cvar_Set("sv_master2", "master.jk2mv.org");
	sv_master[2] = Cvar_Get("sv_master3", "master.jkhub.org", CVAR_ROM);
	Cvar_Set("sv_master3", "master.jkhub.org");
	sv_master[3] = Cvar_Get("sv_master4", "master.ouned.de", CVAR_ROM);
	Cvar_Set("sv_master4", "master.ouned.de");
	sv_master[4] = Cvar_Get("sv_master5", "", CVAR_ARCHIVE | CVAR_GLOBAL);
	sv_master[5] = Cvar_Get("sv_master6", "", CVAR_ARCHIVE | CVAR_GLOBAL);
	sv_master[6] = Cvar_Get("sv_master7", "", CVAR_ARCHIVE | CVAR_GLOBAL);
	sv_master[7] = Cvar_Get("sv_master8", "", CVAR_ARCHIVE | CVAR_GLOBAL);
	sv_reconnectlimit = Cvar_Get ("sv_reconnectlimit", "3", 0);
	sv_showloss = Cvar_Get ("sv_showloss", "0", 0);
	sv_padPackets = Cvar_Get ("sv_padPackets", "0", 0);
	sv_killserver = Cvar_Get ("sv_killserver", "0", 0);
	sv_mapChecksum = Cvar_Get ("sv_mapChecksum", "", CVAR_ROM);

#ifdef SVDEMO
	sv_autoDemo = Cvar_Get("sv_autoDemo", "0", CVAR_ARCHIVE | CVAR_SERVERINFO); // , "Automatically take server-side demos"
	sv_autoDemoBots = Cvar_Get("sv_autoDemoBots", "1", CVAR_ARCHIVE); // , "Record server-side demos for bots"
	sv_autoDemoNewPaths = Cvar_Get("sv_autoDemoNewPaths", "1", CVAR_ARCHIVE); // , "Record server-side demos for bots"
	sv_autoDemoShortPaths = Cvar_Get("sv_autoDemoShortPaths", "1", CVAR_ARCHIVE); // , "Record server-side demos for bots"
	sv_autoDemoMaxMaps = Cvar_Get("sv_autoDemoMaxMaps", "0", CVAR_ARCHIVE);
	sv_demoSpaceSaving = Cvar_Get("sv_demoSpaceSaving", "1", CVAR_ARCHIVE | CVAR_LATCH);// write separate, smaller messages (due to tighter deltas) for serverside demos
	sv_demoPreRecord = Cvar_Get("sv_demoPreRecord", "1", CVAR_ARCHIVE);// , "Activate server demo pre-recording so demos can be retroactively recorded for duration sv_demoPreRecordTime (seconds)");
	sv_demoPreRecordBots = Cvar_Get("sv_demoPreRecordBots", "0", CVAR_ARCHIVE);
	sv_demoPreRecordTime = Cvar_Get("sv_demoPreRecordTime", "15", CVAR_ARCHIVE);// , "How many seconds of past packets should be stored for server demo pre-recording?");
	sv_demoPreRecordKeyframeDistance = Cvar_Get("sv_demoPreRecordKeyframeDistance", "5", CVAR_ARCHIVE);// , "A demo can only start with a gamestate and full non-delta snapshot. How often should we save such a gamestate message? The shorter the distance, the more precisely the pre-record duration will be kept, but also the higher the RAM usage and regularity of non-delta frames being sent to the clients.");
	sv_demoWriteMeta = Cvar_Get("sv_demoWriteMeta", "1", CVAR_ARCHIVE);// , "Enables writing metadata to demos, which can be set by the server/game. This is invisible to normal clients and can be used for storing information about when the demo was recorded, start of the recording, and so on.");
#endif
	sv_ucmdSendback = Cvar_Get("sv_ucmdSendback", "1", CVAR_ARCHIVE); // , "Automatically take server-side demos"
	sv_ucmdSendbackMinCount = Cvar_Get("sv_ucmdSendbackMinCount", "64", CVAR_ARCHIVE); // , "Automatically take server-side demos"

	sv_crossServerCommands = Cvar_Get("sv_crossServerCommands", "0", CVAR_ARCHIVE);
	sv_crossServerCommandRemoteServer = Cvar_Get("sv_crossServerCommandRemoteServer", "", CVAR_ARCHIVE);
	sv_crossServerCommandPassword = Cvar_Get("sv_crossServerCommandPassword", "", CVAR_ARCHIVE);
	sv_crossServerCommandIdent = Cvar_Get("sv_crossServerCommandIdent", "", CVAR_ARCHIVE);

	sv_specAllEnts = Cvar_Get("sv_specAllEnts", "1", CVAR_ARCHIVE | CVAR_SERVERINFO); // Send all entities to spectators
	sv_allowNWHClients = Cvar_Get("sv_allowNWHClients", "0", CVAR_ARCHIVE); // Allow nwh clients to connect, its just a server flag
	sv_allowNWHClientsShortPrefix = Cvar_Get("sv_allowNWHClientsShortPrefix", "1", CVAR_ARCHIVE); // Allow nwh clients to connect, its just a server flag
	sv_autoRecover = Cvar_Get("sv_autoRecover", "0", CVAR_ARCHIVE); // Auto restart the server on an error
	sv_autoRecoverWait = Cvar_Get("sv_autoRecoverWait", "200", CVAR_ARCHIVE); // Adds a wait command with this value before reloading a map
	sv_autoRecoverMap = Cvar_Get("sv_autoRecoverMap", "ffa_bespin", CVAR_ARCHIVE); // Which map to recover to

//	sv_debugserver = Cvar_Get ("sv_debugserver", "0", 0);

	sv_hibernateFps = Cvar_Get("sv_hibernateFps", "4", CVAR_ARCHIVE | CVAR_GLOBAL);
	mv_apiConnectionless = Cvar_Get("mv_apiConnectionless", "1", CVAR_ARCHIVE | CVAR_INIT | CVAR_VM_NOWRITE);
	sv_pingFix = Cvar_Get("sv_pingFix", "1", CVAR_ARCHIVE);
	sv_maxPacketUserCmds = Cvar_Get("sv_maxPacketUserCmds", "128", CVAR_ARCHIVE | CVAR_SYSTEMINFO);
	sv_autoWhitelist = Cvar_Get("sv_autoWhitelist", "1", CVAR_ARCHIVE | CVAR_GLOBAL);
	sv_dynamicSnapshots = Cvar_Get("sv_dynamicSnapshots", "1", CVAR_ARCHIVE);
	sv_snapShotPacketBackup = Cvar_Get("sv_snapShotPacketBackup", QUOTEME(PACKET_BACKUP), CVAR_ARCHIVE | CVAR_LATCH);
	sv_snapShotEntitiesBackup = Cvar_Get("sv_snapShotEntitiesBackup", "64", CVAR_ARCHIVE | CVAR_LATCH);


#if _DEBUG
	if (SV_NeedResetTime()) {
		svs.time = (int64_t)UINT32_MAX - 20000;
	}
#endif

	SP_Register("str_server",SP_REGISTER_REQUIRED);

	// initialize bot cvars so they are listed and can be set before loading the botlib
	SV_BotInitCvars();

	// init the botlib here because we need the pre-compiler in the UI
	SV_BotInitBotLib();

	SVC_LoadWhitelist();
}


/*
==================
SV_FinalMessage

Used by SV_Shutdown to send a final message to all
connected clients before the server goes down.  The messages are sent immediately,
not just stuck on the outgoing message list, because the server is going
to totally exit after returning from this function.
==================
*/
void SV_FinalMessage( char *message ) {
	int			i, j;
	client_t	*cl;

	// send it twice, ignoring rate
	for ( j = 0 ; j < 2 ; j++ ) {
		for (i=0, cl = svs.clients ; i < sv_maxclients->integer+GHOSTCLIENTS ; i++, cl++) {
			if (cl->state >= CS_CONNECTED) {
				// don't send a disconnect to a local client
#ifdef USE_MULTIVIEW
				if ( cl->netchan.remoteAddress.type != NA_LOOPBACK && !cl->isMultiviewRecorder ) {
#else
				if ( cl->netchan.remoteAddress.type != NA_LOOPBACK ) {
#endif
					SV_SendServerCommand( cl, "print \"%s\n\"", message );
					SV_SendServerCommand( cl, "disconnect" );
				}
				// force a snapshot to be sent
				cl->nextSnapshotTime = -1;
				SV_SendClientSnapshot( cl );
			}
		}
	}
}


/*
================
SV_Shutdown

Called when each game quits,
before Sys_Quit or Sys_Error
================
*/
void SV_Shutdown( char *finalmsg )
{
	if ( !com_sv_running || !com_sv_running->integer )
	{
		return;
	}

	Com_Printf( "----- Server Shutdown (%s) -----\n", finalmsg );

	if ( svs.clients && !com_errorEntered ) {
		SV_FinalMessage( finalmsg );
	}

#ifdef SVDEMO
	SV_StopAutoRecordDemos();
#endif

	SV_RemoveOperatorCommands();
	SV_MasterShutdown();
	SV_ShutdownGameProgs();
/*
Ghoul2 Insert Start
*/
 	// de allocate the snapshot entities
	if (svs.snapshotEntities)
	{
		delete[] svs.snapshotEntities;
		svs.snapshotEntities = NULL;
	}
#ifdef USE_MULTIVIEW
	if (svs.snapshotPSF)
	{
		delete[] svs.snapshotPSF;
		svs.snapshotPSF = NULL;
	}
#endif

#ifdef G2_COLLISION_ENABLED
	if ( com_dedicated->integer && G2VertSpaceServer)
	{
		delete G2VertSpaceServer;
		G2VertSpaceServer = 0;
	}
#endif

	// free current level
	SV_ClearServer();

#ifdef SVDEMO
	SV_ClearAllDemoPreRecord();
#endif

	// free server static data
	if ( svs.clients ) {
		Z_Free( svs.clients );
	}
	Com_Memset( &svs, 0, sizeof( svs ) );

#if _DEBUG
	if (SV_NeedResetTime()) {
		svs.time = (int64_t)UINT32_MAX - 20000;
	}
#endif

	Cvar_Set( "sv_running", "0" );
	Cvar_Set("ui_singlePlayerActive", "0");

	Com_Printf( "---------------------------\n" );

	// disconnect any local clients
	CL_Disconnect( qfalse );

	NET_HTTP_StopServer();
	sv.http_port = 0;

	if (com_errorEntered && sv_autoRecover->integer && *sv_autoRecoverMap->string) {
		Cbuf_AddText(va("wait %d;map %s\n", sv_autoRecoverWait->integer, sv_autoRecoverMap->string));
	}
}

