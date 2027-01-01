// common.c -- misc functions used in client and server

#include <math.h>
#include <setjmp.h>
#ifndef WIN32
# include <fenv.h>
#endif

#include "../qcommon/randombytes.h"
#include "../qcommon/q_shared.h"
#include "../sys/sys_local.h"
#include "qcommon.h"
#include "../client/client.h"
#include "../server/server.h"
#include "strip.h"
#include "stringed_ingame.h"
#include <mv_setup.h>
#ifdef WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif


#include "mariadb.h"
#include <mutex>

qboolean serverIsTommyTernal = qfalse;
qboolean serverIsNWH = qfalse;
int tommyTernalFlags = 0;
const int supportedCoolApiFeatures =
  COOL_APIFEATURE_SETPREDICTEDMOVEMENT
| COOL_APIFEATURE_GETTEMPORARYUSERCMD
| COOL_APIFEATURE_EXPANDEDSETUSERCMD
| COOL_APIFEATURE_EZDEMOCGAMEBUFFER
| COOL_APIFEATURE_GETTIMESINCESNAPRECEIVED
#ifdef USE_MARIADB
| COOL_APIFEATURE_MARIADB
#endif
| COOL_APIFEATURE_MVAPI_PLAYERSNAPSHOT_SNEAKPEEK
| COOL_APIFEATURE_G_SETBRUSHMODELCONTENTFLAGS
| COOL_APIFEATURE_G_USERCMDSTORE
| COOL_APIFEATURE_RESOLUTIONCHANGED
| COOL_APIFEATURE_NONEPSILONTRACE
| COOL_APIFEATURE_MVSHAREDENTITY_REALCLIENTS
| COOL_APIFEATURE_SENDBACKUCMD_GAMEGENERATED
| COOL_APIFEATURE_SETUSERANGLES
| COOL_APIFEATURE_VMCUSTOMFLAGS
| COOL_APIFEATURE_KEEPZOMBIE
| COOL_APIFEATURE_CUSTOMEPSILONTRACE
| COOL_APIFEATURE_ADDMEMECOMMAND
| COOL_APIFEATURE_JEDI_ACADEMY
| COOL_APIFEATURE_CROSS_SERVER_COMMANDS
| COOL_APIFEATURE_G_UPDATESPECTATORS
| COOL_APIFEATURE_BENCHMARKING
| COOL_APIFEATURE_PRETRACE_TRACE
| COOL_APIFEATURE_MVAPI_SUBMODELBYPASS_SNEAKPEEK
| COOL_APIFEATURE_FASTHULLTRACE
| COOL_APIFEATURE_CLIENTREALNAME
| COOL_APIFEATURE_ASCIIMINIMAP
| COOL_APIFEATURE_INPVSENTITY
;
const int supportedCoolApiVMFeatures =
COOL_APIFEATURE_VMGAME_FLAG_SEGMENTEDREPLAY
| COOL_APIFEATURE_VMGAME_GAME_FIX_TRACECALLS
;

Benchmarking benchmark;

#define MAX_NUM_ARGVS	50

#define MIN_DEDICATED_COMHUNKMEGS 16//1 //We need more than 1 for VMs when we are also using temporary hunk memory for bot nav functions
#define MIN_COMHUNKMEGS 128 //NOTE: Was 56
#define DEF_COMHUNKMEGS "512"
#define DEF_COMHUNKMEGS_DEDICATED "128"
//#define DEF_COMZONEMEGS "16"

////////////////////////////////////////////////
//
#ifdef TAGDEF	// itu?
#undef TAGDEF
#endif
#define TAGDEF(blah) #blah
static const char * const psTagStrings[TAG_COUNT+1]=	// +1 because TAG_COUNT will itself become a string here. Oh well.
{
	#include "../qcommon/tags.h"
};
//
////////////////////////////////////////////////

static void Z_Details_f(void);

static jmp_buf abortframe;		// an ERR_DROP occured, exit the entire frame

static fileHandle_t logfile;
fileHandle_t	com_journalFile;			// events are written here
fileHandle_t	com_journalDataFile;		// config files are written here

cvar_t	*com_viewlog;
cvar_t	*com_speeds;
cvar_t	*com_developer;
cvar_t	*com_dedicated;
cvar_t	*com_timescale;
//cvar_t	*com_sv_maxPacketUserCmds;
cvar_t	*com_fixedtime;
cvar_t	*com_journal;
cvar_t	*com_timedemo;
cvar_t	*com_sv_running;
cvar_t	*com_cl_running;
cvar_t	*com_logfile;		// 1 = buffer log, 2 = flush after each print
cvar_t	*com_showtrace;
cvar_t	*com_version;
cvar_t	*com_blood;
cvar_t	*com_buildScript;	// for automated data building scripts
cvar_t	*com_introPlayed;
cvar_t	*cl_paused;
cvar_t	*sv_paused;
cvar_t	*com_cameraMode;
cvar_t	*com_busyWait;
cvar_t	*com_silentScreenshots;
cvar_t	*com_randomFixes; // fixes to random seeding.

cvar_t	*com_cool_apiFeatures;
cvar_t	*com_cool_apiDBVersion;
cvar_t	*com_cool_apiJKAVersion;
cvar_t	*com_cool_apiUserCmdStoreVersion;
cvar_t	*com_cool_supportedCoolApiVMFeatures;

cvar_t	*mv_apienabled;
cvar_t	*com_timestamps;
cvar_t	*com_debugMessage;

cvar_t	*com_basePathLibraries; // forces dll/so loading from basepath instead of base/eternaljk2 subfolder. bitmask: game, cgame, ui

cvar_t	*mg_loglevel;

#ifdef _WIN32
cvar_t	*com_affinity;
cvar_t	*com_priority;
#endif

cvar_t	*com_renderfps;
cvar_t	*com_hunkDynamic;
cvar_t	*cl_commandsize;//Loda - FPS UNLOCK ENGINE

// com_speeds times
int		time_game;
int		time_frontend;		// renderer frontend time
int		time_backend;		// renderer backend time

int			com_frameTime;
int			com_frameMsec;
int			com_frameNumber;

qboolean	com_errorEntered;
qboolean	com_fullyInitialized;
qboolean	com_demoplaying;

static int com_initTime;

void Com_WriteConfig_f( void );
void Com_WriteConfigDiff_f( void );
void Com_WriteConfigDiffRealtime_f( void );
void CIN_CloseAllVideos();



//============================================================================
// Benchmarking



//============================================================================

static qboolean	rd_silent;
static char		*rd_buffer;
static size_t	rd_buffersize;
static void		(*rd_flush)( char *buffer );
static char	com_errorMessage[MAXPRINTMSG];
static errorParm_t com_errorCode;

void Com_BeginRedirect (char *buffer, size_t buffersize, void (*flush)( char *), qboolean silent)
{
	rd_silent = silent;
	if (!buffer || !buffersize || !flush)
		return;
	rd_buffer = buffer;
	rd_buffersize = buffersize;
	rd_flush = flush;

	*rd_buffer = 0;
}

void Com_EndRedirect (void)
{
	if ( rd_flush ) {
		rd_flush(rd_buffer);
	}

	rd_silent = qfalse;
	rd_buffer = NULL;
	rd_buffersize = 0;
	rd_flush = NULL;
}

qboolean Com_OutputRedirected()
{
	return (qboolean)(rd_buffer || rd_flush || rd_buffersize);
}

static void Com_Puts_Ext( qboolean extendedColors, qboolean skipNotify, const char *msg )
{
	const char *p = msg;

	static qboolean opening_qconsole = qfalse;

	if ( rd_buffer ) {
		if (strlen (msg) + strlen(rd_buffer) + strlen(S_COLOR_WHITE) + 1 > rd_buffersize) {
			rd_flush(rd_buffer);
			*rd_buffer = 0;
		}
		Q_strcat(rd_buffer, rd_buffersize, S_COLOR_WHITE);
		Q_strcat(rd_buffer, rd_buffersize, msg);
	}

	// echo to console if we're not a dedicated server
	if ( com_dedicated && !com_dedicated->integer && !rd_silent ) {
		CL_ConsolePrint( msg, extendedColors, skipNotify );
	}

	while (*p) {
		static qboolean	newLine = qtrue;
		char			line[MAXPRINTMSG];
		size_t			lineLen;

		if (newLine && com_timestamps && com_timestamps->integer) {
			qtime_t	t;

			Com_RealTime(&t);
			Com_sprintf(line, sizeof(line), "%04i-%02i-%02i %02i:%02i:%02i ",
				1900 + t.tm_year, 1 + t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
			lineLen = strlen(line);
			newLine = qfalse;
		} else {
			if (const char *s = strchr(p, '\n')) {
				lineLen = (size_t)(s - p + 1);
				newLine = qtrue;
			} else {
				lineLen = strlen(p);
			}

			Com_Memcpy(line, p, lineLen);
			line[lineLen] = '\0';
			p += lineLen;
		}

		// echo to dedicated console and early console
		Sys_Print( line, extendedColors );

		// logfile
		if ( com_logfile && com_logfile->integer ) {
			// TTimo: only open the qconsole.log if the filesystem is in an initialized state
			//   also, avoid recursing in the qconsole.log opening (i.e. if fs_debug is on)
			if ( !logfile && FS_Initialized() && !opening_qconsole ) {
				struct tm *newtime;
				time_t aclock;

				opening_qconsole = qtrue;

				time( &aclock );
				newtime = localtime( &aclock );

				logfile = FS_FOpenFileWrite( "qconsole.log" );
				if ( logfile ) {
					Com_Printf( "logfile opened on %s\n", asctime( newtime ) );

					if ( com_logfile->integer > 1 ) {
						// force it to not buffer so we get valid
						// data even if we are crashing
						FS_ForceFlush(logfile);
					}
				} else {
					//logfile = -1;
					//Com_Printf( "Couldn't open qconsole.log\n");
					Com_Printf("Opening qconsole.log failed!\n");
					Cvar_SetValue("logfile", 0);
				}
			}
			if ( logfile > 0 && FS_Initialized()) {
				//FS_Write(line, lineLen, logfile);
				FS_Write(line, strlen(line), logfile);
			}
		}
	}

#if defined(_WIN32) && defined(DEBUG)
	if ( *msg )
	{
		OutputDebugStringA ( Q_CleanStr((char *)msg, (qboolean)MV_USE102COLOR, serverIsTommyTernal) );
		OutputDebugStringA ("\n");
	}
#endif
}

/*
=============
Com_Printf

Both client and server can use this, and it will output
to the apropriate place.

A raw string should NEVER be passed as fmt, because of "%f" type crashers.
=============
*/
std::recursive_mutex printfLock;
void QDECL Com_Printf(PRINTF_FORMAT_STRING const char *fmt, ... )
{
	std::lock_guard<std::recursive_mutex> l(printfLock);
	va_list		argptr;
	char		msg[MAXPRINTMSG];

	va_start (argptr,fmt);
	Q_vsnprintf (msg,sizeof(msg),fmt,argptr);
	va_end (argptr);

	Com_Puts_Ext( qfalse, qfalse, msg );
}

void QDECL Com_Printf_Ext( qboolean extendedColors, PRINTF_FORMAT_STRING const char *fmt, ... )
{
	va_list		argptr;
	char		msg[MAXPRINTMSG];

	va_start (argptr,fmt);
	Q_vsnprintf (msg,sizeof(msg),fmt,argptr);
	va_end (argptr);

	Com_Puts_Ext( extendedColors, qfalse, msg);
}

void QDECL Com_Printf_MV( int flags, PRINTF_FORMAT_STRING const char *fmt, ... )
{
	va_list		argptr;
	char		msg[MAXPRINTMSG];

	va_start (argptr,fmt);
	Q_vsnprintf (msg,sizeof(msg),fmt,argptr);
	va_end (argptr);

	Com_Puts_Ext( qfalse, (qboolean)(flags & MVPRINT_SKIPNOTIFY), msg );
}


/*
================
Com_DPrintf

A Com_Printf that only shows up if the "developer" cvar is set
================
*/
void QDECL Com_DPrintf( PRINTF_FORMAT_STRING const char *fmt, ...) {
	va_list		argptr;
	char		msg[MAXPRINTMSG];

	if ( !com_developer || !com_developer->integer ) {
		return;			// don't confuse non-developers with techie stuff...
	}

	va_start (argptr,fmt);
	Q_vsnprintf (msg,sizeof(msg),fmt,argptr);
	va_end (argptr);

	Com_Puts_Ext (qfalse, qfalse, msg);
}

// Outputs to the VC / Windows Debug window (only in debug compile)
void QDECL Com_OPrintf(PRINTF_FORMAT_STRING const char *fmt, ...)
{
	va_list		argptr;
	char		msg[MAXPRINTMSG];

	va_start (argptr,fmt);
	Q_vsnprintf (msg,sizeof(msg),fmt,argptr);
	va_end (argptr);
#ifdef WIN32
	OutputDebugStringA(msg);
#else
	printf("%s", msg);
#endif
}

void Com_CatchError(void)
{
	switch (com_errorCode) {
	case ERR_SERVERDISCONNECT:
		VM_Forced_Unload_Start();
		CL_Disconnect(qtrue);
		CL_FlushMemory(qtrue);
		VM_Forced_Unload_Done();
		com_errorEntered = qfalse;
		Com_EndRedirect();
		break;
	case ERR_DROP:
		Com_Printf("********************\n");
		Com_Printf("ERROR: %s\n", com_errorMessage);
		Sys_PrintBacktrace();
		Com_Printf("********************\n");
		// fallthrough
	case ERR_DISCONNECT:
		VM_Forced_Unload_Start();
		SV_Shutdown(va("Server crashed: %s", com_errorMessage));
		CL_Disconnect(qtrue);
		CL_FlushMemory(qtrue);
		VM_Forced_Unload_Done();
		com_errorEntered = qfalse;
		Com_EndRedirect();
		break;
	default:
		break;
	}
}

/*
=============
Com_Error

Both client and server can use this, and it will
do the apropriate things.
=============
*/
Q_NORETURN void QDECL Com_Error( errorParm_t code, PRINTF_FORMAT_STRING const char *fmt, ... ) {
	va_list		argptr;
	static int	lastErrorTime;
	static int	errorCount;
	int			currentTime;

	// when we are running automated scripts, make sure we
	// know if anything failed
	if ( com_buildScript != NULL && com_buildScript->integer ) {
		code = ERR_FATAL;
	}

	if ( com_dedicated != NULL && com_dedicated->integer && !(sv_autoRecover && sv_autoRecover->integer && com_sv_running && com_sv_running->integer) ) {
		code = ERR_FATAL;
	}

#ifndef DEDICATED
	clRenderInfo.wallhackOk = qtrue;
#endif

	// make sure we can get at our local stuff
	FS_PureServerSetLoadedPaks( "", "" );

	// if we are getting a solid stream of ERR_DROP, do an ERR_FATAL
	currentTime = Sys_Milliseconds();
	if ( currentTime - lastErrorTime < 100 ) {
		if ( ++errorCount > 3 ) {
			code = ERR_FATAL;
		}
	} else {
		errorCount = 0;
	}
	lastErrorTime = currentTime;

	if ( com_errorEntered ) {
		Sys_Error( "recursive error after: %s\n", com_errorMessage );
	}
	com_errorEntered = qtrue;

	va_start (argptr,fmt);
	Q_vsnprintf (com_errorMessage,sizeof(com_errorMessage),fmt,argptr);
	va_end (argptr);

	if ( code != ERR_DISCONNECT ) {
		Cvar_Get("com_errorMessage", "", CVAR_ROM);	//give com_errorMessage a default so it won't come back to life after a resetDefaults
		Cvar_Set("com_errorMessage", com_errorMessage);
	}

	com_errorCode = code;

	switch (code) {
	case ERR_SERVERDISCONNECT:
	case ERR_DROP:
	case ERR_DISCONNECT:
		longjmp(abortframe, 1);
	default:
		VM_Forced_Unload_Start();
		CL_Shutdown ();
		SV_Shutdown (va("Server fatal crashed: %s", com_errorMessage));
		VM_Forced_Unload_Done();
	}

	Com_Shutdown ();

	Sys_Error ("%s\n", com_errorMessage);
}


/*
=============
Com_Quit_f

Both client and server can use this, and it will
do the apropriate things.
=============
*/
void Com_Quit_f( void ) {
	// don't try to shutdown if we are in a recursive error
	if ( !com_errorEntered ) {
		VM_Forced_Unload_Start();
		SV_Shutdown ("Server quit");
		CL_Shutdown ();
		VM_Forced_Unload_Done();
		Com_Shutdown ();
		FS_Shutdown(qtrue, qfalse);
		DB_Shutdown();
	}
	Sys_Quit ();
}

Q_NORETURN void Com_Quit( int signal ) {
	char msg[64];

	if (signal) {
		Com_sprintf(msg, sizeof(msg), "Received signal: %d", signal);
	} else {
		Com_sprintf(msg, sizeof(msg), "Server quit");
	}

	VM_Forced_Unload_Start();
	SV_Shutdown (msg);
	CL_Shutdown ();
	VM_Forced_Unload_Done();
	Com_Shutdown ();
	FS_Shutdown(qtrue, qfalse);
	DB_Shutdown();
	Sys_Quit ();
}


/*
============================================================================

COMMAND LINE FUNCTIONS

+ characters seperate the commandLine string into multiple console
command lines.

All of these are valid:

quake3 +set test blah +map test
quake3 set test blah+map test
quake3 set test blah + map test

============================================================================
*/

#define	MAX_CONSOLE_LINES	32
int		com_numConsoleLines;
char	*com_consoleLines[MAX_CONSOLE_LINES];

/*
==================
Com_ParseCommandLine

Break it up into multiple console lines
==================
*/
void Com_ParseCommandLine( char *commandLine ) {
	com_consoleLines[0] = commandLine;
	com_numConsoleLines = 1;

	while ( *commandLine ) {
		// look for a + seperating character
		// if commandLine came from a file, we might have real line seperators
		if ( *commandLine == '+' || *commandLine == '\n' ) {
			if ( com_numConsoleLines == MAX_CONSOLE_LINES ) {
				return;
			}
			com_consoleLines[com_numConsoleLines] = commandLine + 1;
			com_numConsoleLines++;
			*commandLine = 0;
		}
		commandLine++;
	}
}


/*
===================
Com_SafeMode

Check for "safe" on the command line, which will
skip loading of jk2mvconfig.cfg
===================
*/
qboolean Com_SafeMode( void ) {
	int		i;

	for ( i = 0 ; i < com_numConsoleLines ; i++ ) {
		Cmd_TokenizeString( com_consoleLines[i] );
		if ( !Q_stricmp( Cmd_Argv(0), "safe" )
			|| !Q_stricmp( Cmd_Argv(0), "cvar_restart" ) ) {
			com_consoleLines[i][0] = 0;
			return qtrue;
		}
	}
	return qfalse;
}


/*
===============
Com_StartupVariable

Searches for command line parameters that are set commands.
If match is not NULL, only that cvar will be looked for.
That is necessary because cddir and basedir need to be set
before the filesystem is started, but all other sets shouls
be after execing the config and default.
===============
*/
void Com_StartupVariable( const char *match ) {
	int		i;
	char	*s;
	cvar_t	*cv;

	for (i=0 ; i < com_numConsoleLines ; i++) {
		Cmd_TokenizeString( com_consoleLines[i] );
		if ( strcmp( Cmd_Argv(0), "set" ) ) {
			continue;
		}

		s = Cmd_Argv(1);
		if ( !match || !strcmp( s, match ) ) {
			Cvar_Set( s, Cmd_ArgsFrom(2) );
			cv = Cvar_Get( s, "", 0 );
			cv->flags |= CVAR_USER_CREATED;
//			com_consoleLines[i] = 0;
		}
	}
}


/*
=================
Com_AddStartupCommands

Adds command line parameters as script statements
Commands are seperated by + signs

Returns qtrue if any late commands were added, which
will keep the demoloop from immediately starting
=================
*/
qboolean Com_AddStartupCommands( void ) {
	int		i;
	qboolean	added;

	added = qfalse;
	// quote every token, so args with semicolons can work
	for (i=0 ; i < com_numConsoleLines ; i++) {
		if ( !com_consoleLines[i] || !com_consoleLines[i][0] ) {
			continue;
		}

		// set commands won't override menu startup
		if ( Q_stricmpn( com_consoleLines[i], "set ", 4 ) ) {
			added = qtrue;
		}
		Cbuf_AddText( com_consoleLines[i] );
		Cbuf_AddText( "\n" );
	}

	return added;
}


//============================================================================

void Info_Print( const char *s ) {
	char	key[512];
	char	value[512];
	char	*o;
	int		l;

	if (*s == '\\')
		s++;
	while (*s)
	{
		o = key;
		while (*s && *s != '\\')
			*o++ = *s++;

		l = (int)(o - key);
		if (l < 20)
		{
			Com_Memset (o, ' ', 20-l);
			key[20] = 0;
		}
		else
			*o = 0;
		Com_Printf ("%s", key);

		if (!*s)
		{
			Com_Printf ("MISSING VALUE\n");
			return;
		}

		o = value;
		s++;
		while (*s && *s != '\\')
			*o++ = *s++;
		*o = 0;

		if (*s)
			s++;
		Com_Printf ("%s\n", value);
	}
}

/*
============
Com_StringContains
============
*/
static const char *Com_StringContains(const char *str1, const char *str2, int casesensitive) {
	int		len, i, j;

	len = Q_strlen(str1) - Q_strlen(str2);
	for (i = 0; i <= len; i++, str1++) {
		for (j = 0; str2[j]; j++) {
			if (casesensitive) {
				if (str1[j] != str2[j]) {
					break;
				}
			}
			else {
				if (toupper(str1[j]) != toupper(str2[j])) {
					break;
				}
			}
		}
		if (!str2[j]) {
			return str1;
		}
	}
	return NULL;
}

/*
============
Com_Filter
============
*/
int Com_Filter(const char *filter, const char *name, int casesensitive)
{
	char buf[MAX_TOKEN_CHARS];
	const char *ptr;
	int i, found;

	while(*filter) {
		if (*filter == '*') {
			filter++;
			for (i = 0; *filter; i++) {
				if (*filter == '*' || *filter == '?') break;
				buf[i] = *filter;
				filter++;
			}
			buf[i] = '\0';
			if (strlen(buf)) {
				ptr = Com_StringContains(name, buf, casesensitive);
				if (!ptr) return qfalse;
				name = ptr + strlen(buf);
			}
		}
		else if (*filter == '?') {
			filter++;
			name++;
		}
		else if (*filter == '[' && *(filter+1) == '[') {
			filter++;
		}
		else if (*filter == '[') {
			filter++;
			found = qfalse;
			while(*filter && !found) {
				if (*filter == ']' && *(filter+1) != ']') break;
				if (*(filter+1) == '-' && *(filter+2) && (*(filter+2) != ']' || *(filter+3) == ']')) {
					if (casesensitive) {
						if (*name >= *filter && *name <= *(filter+2)) found = qtrue;
					}
					else {
						if (toupper(*name) >= toupper(*filter) &&
							toupper(*name) <= toupper(*(filter+2))) found = qtrue;
					}
					filter += 3;
				}
				else {
					if (casesensitive) {
						if (*filter == *name) found = qtrue;
					}
					else {
						if (toupper(*filter) == toupper(*name)) found = qtrue;
					}
					filter++;
				}
			}
			if (!found) return qfalse;
			while(*filter) {
				if (*filter == ']' && *(filter+1) != ']') break;
				filter++;
			}
			filter++;
			name++;
		}
		else {
			if (casesensitive) {
				if (*filter != *name) return qfalse;
			}
			else {
				if (toupper(*filter) != toupper(*name)) return qfalse;
			}
			filter++;
			name++;
		}
	}
	return qtrue;
}

/*
============
Com_FilterPath
============
*/
int Com_FilterPath(char *filter, const char *name, int casesensitive)
{
	int i;
	char new_filter[MAX_QPATH];
	char new_name[MAX_QPATH];

	for (i = 0; i < MAX_QPATH-1 && filter[i]; i++) {
		if ( filter[i] == '\\' || filter[i] == ':' ) {
			new_filter[i] = '/';
		}
		else {
			new_filter[i] = filter[i];
		}
	}
	new_filter[i] = '\0';
	for (i = 0; i < MAX_QPATH-1 && name[i]; i++) {
		if ( name[i] == '\\' || name[i] == ':' ) {
			new_name[i] = '/';
		}
		else {
			new_name[i] = name[i];
		}
	}
	new_name[i] = '\0';
	return Com_Filter(new_filter, new_name, casesensitive);
}

/*
============
Com_HashKey
============
*/
int Com_HashKey(const char *string, int maxlen) {
	int hash, i;

	hash = 0;
	for (i = 0; i < maxlen && string[i] != '\0'; i++) {
		char	ch = string[i];

		if (!Q_isascii(ch) || ch == '%') {
			ch = '.';
		}

		hash += ch * (119 + i);
	}
	hash = (hash ^ (hash >> 10) ^ (hash >> 20));
	return hash;
}

/*
================
Com_RealTime
================
*/
int Com_RealTime(qtime_t *qtime) {
	time_t t;
	struct tm *tms;

	t = time(NULL);
	if (!qtime)
		return (int)t;

	tms = localtime(&t);
	if (tms) {
		qtime->tm_sec = tms->tm_sec;
		qtime->tm_min = tms->tm_min;
		qtime->tm_hour = tms->tm_hour;
		qtime->tm_mday = tms->tm_mday;
		qtime->tm_mon = tms->tm_mon;
		qtime->tm_year = tms->tm_year;
		qtime->tm_wday = tms->tm_wday;
		qtime->tm_yday = tms->tm_yday;
		qtime->tm_isdst = tms->tm_isdst;
	} else {
		Com_Memset(qtime, 0, sizeof(qtime_t));
	}

    // there is no other way then casting
    // since mods could use the unix time
	return (int)t;
}



// This handles zone memory allocation.
// It is a wrapper around malloc with a tag id and a magic number at the start

#define ZONE_MAGIC			0x21436587

typedef struct zoneHeader_s
{
		int					iMagic;
		memtag_t			eTag;
		int					iSize;
struct	zoneHeader_s		*pNext;
struct	zoneHeader_s		*pPrev;
} zoneHeader_t;

typedef struct
{
	int iMagic;

} zoneTail_t;

static inline zoneTail_t *ZoneTailFromHeader(zoneHeader_t *pHeader)
{
  return (zoneTail_t*) ((char*)(pHeader + 1) + PAD(pHeader->iSize, alignof(zoneTail_t)));
}

#ifdef DETAILED_ZONE_DEBUG_CODE
map <void*,int> mapAllocatedZones;
#endif


typedef struct zoneStats_s
{
	int		iCount;
	int		iCurrent;
	int		iPeak;

	// I'm keeping these updated on the fly, since it's quicker for cache-pool
	//	purposes rather than recalculating each time...
	//
	int		iSizesPerTag [TAG_COUNT];
	int		iCountsPerTag[TAG_COUNT];

} zoneStats_t;

typedef struct zone_s
{
	zoneStats_t				Stats;
	zoneHeader_t			Header;
} zone_t;

cvar_t	*com_validateZone;

static zone_t	TheZone = {};




// Scans through the linked list of mallocs and makes sure no data has been overwritten

void Z_Validate(void)
{
	if(!com_validateZone || !com_validateZone->integer)
	{
		return;
	}

	zoneHeader_t *pMemory = TheZone.Header.pNext;
	while (pMemory)
	{
		#ifdef DETAILED_ZONE_DEBUG_CODE
		// this won't happen here, but wtf?
		int& iAllocCount = mapAllocatedZones[pMemory];
		if (iAllocCount <= 0)
		{
			Com_Error(ERR_FATAL, "Z_Validate(): Bad block allocation count!");
			return;
		}
		#endif

		if(pMemory->iMagic != ZONE_MAGIC)
		{
			Com_Error(ERR_FATAL, "Z_Validate(): Corrupt zone header!");
			return;
		}

		if (ZoneTailFromHeader(pMemory)->iMagic != ZONE_MAGIC)
		{
			Com_Error(ERR_FATAL, "Z_Validate(): Corrupt zone tail!");
			return;
		}

		pMemory = pMemory->pNext;
	}
}



// static mem blocks to reduce a lot of small zone overhead
//
typedef struct
{
	zoneHeader_t	Header;
//	byte mem[0];
	zoneTail_t		Tail;
} StaticZeroMem_t;

typedef struct
{
	zoneHeader_t	Header;
	const byte		mem[2];
	zoneTail_t		Tail;
} StaticMem_t;

static const StaticZeroMem_t gZeroMalloc  =
	{ {ZONE_MAGIC, TAG_STATIC,0,NULL,NULL},{ZONE_MAGIC}};
static const StaticMem_t gEmptyString =
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'\0', '\0'}, {ZONE_MAGIC}};
static const StaticMem_t gNumberString[] = {
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'0', '\0'}, {ZONE_MAGIC}},
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'1', '\0'}, {ZONE_MAGIC}},
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'2', '\0'}, {ZONE_MAGIC}},
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'3', '\0'}, {ZONE_MAGIC}},
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'4', '\0'}, {ZONE_MAGIC}},
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'5', '\0'}, {ZONE_MAGIC}},
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'6', '\0'}, {ZONE_MAGIC}},
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'7', '\0'}, {ZONE_MAGIC}},
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'8', '\0'}, {ZONE_MAGIC}},
	{ {ZONE_MAGIC, TAG_STATIC,2,NULL,NULL}, {'9', '\0'}, {ZONE_MAGIC}},
};

static qboolean gbMemFreeupOccured = qfalse;
void *Z_Malloc(int iSize, memtag_t eTag, qboolean bZeroit /* = qfalse */)
{
	qboolean triedGlFinish = qfalse;
	gbMemFreeupOccured = qfalse;

	if (iSize == 0)
	{
		zoneHeader_t *pMemory = (zoneHeader_t *) &gZeroMalloc;
		return &pMemory[1];
	}

	int iRealSize = sizeof(zoneHeader_t) + PAD(iSize, alignof(zoneTail_t)) + sizeof(zoneTail_t);

	// Allocate a chunk...
	//
	zoneHeader_t *pMemory = NULL;
	while (pMemory == NULL)
	{

		if (gbMemFreeupOccured)
		{
			Sys_Sleep(1000);	// sleep for a second, so Windows has a chance to shuffle mem to de-swiss-cheese it (TA: ported from JA)
		}

		if (bZeroit) {
			pMemory = (zoneHeader_t *) calloc ( iRealSize, 1 );
		} else {
			pMemory = (zoneHeader_t *) malloc ( iRealSize );
		}
		if (!pMemory)
		{
			// new bit, if we fail to malloc memory, try dumping some of the cached stuff that's non-vital and try again...
			//

			// ditch the BSP cache...
			//
			extern qboolean CM_DeleteCachedMap(qboolean bGuaranteedOkToDelete);
			if (CM_DeleteCachedMap(qfalse))
			{
				gbMemFreeupOccured = qtrue;
				continue;		// we've just ditched a whole load of memory, so try again with the malloc
			}


			// ditch any sounds not used on this level...
			//
			extern qboolean SND_RegisterAudio_LevelLoadEnd(qboolean bDeleteEverythingNotUsedThisLevel);
			if (SND_RegisterAudio_LevelLoadEnd(qtrue))
			{
				gbMemFreeupOccured = qtrue;
				continue;		// we've dropped at least one sound, so try again with the malloc
			}

#ifndef DEDICATED
			// ditch any image_t's (and associated GL memory) not used on this level...
			//
			extern qboolean RE_RegisterImages_LevelLoadEnd(void);
			if (RE_RegisterImages_LevelLoadEnd())
			{
				gbMemFreeupOccured = qtrue;
				continue;		// we've dropped at least one image, so try again with the malloc
			}
#endif

			// ditch the model-binaries cache...  (must be getting desperate here!)
			//
			extern qboolean RE_RegisterModels_LevelLoadEnd(qboolean bDeleteEverythingNotUsedThisLevel);
			if (RE_RegisterModels_LevelLoadEnd(qtrue))
			{
				gbMemFreeupOccured = qtrue;
				continue;
			}

			// as a last panic measure, dump all the audio memory, but not if we're in the audio loader
			//	(which is annoying, but I'm not sure how to ensure we're not dumping any memory needed by the sound
			//	currently being loaded if that was the case)...
			//
			// note that this keeps querying until it's freed up as many bytes as the requested size, but freeing
			//	several small blocks might not mean that one larger one is satisfiable after freeup, however that'll
			//	just make it go round again and try for freeing up another bunch of blocks until the total is satisfied
			//	again (though this will have freed twice the requested amount in that case), so it'll either work
			//	eventually or not free up enough and drop through to the final ERR_DROP. No worries...
			//
			extern qboolean gbInsideLoadSound;
			extern int SND_FreeOldestSound();
			if (!gbInsideLoadSound)
			{
				int iBytesFreed = SND_FreeOldestSound();
				if (iBytesFreed)
				{
					int iTheseBytesFreed = 0;
					while ( (iTheseBytesFreed = SND_FreeOldestSound()) != 0)
					{
						iBytesFreed += iTheseBytesFreed;
						if (iBytesFreed >= iRealSize)
							break;	// early opt-out since we've managed to recover enough (mem-contiguity issues aside)
					}
					gbMemFreeupOccured = qtrue;
					continue;
				}
			}

#ifndef DEDICATED 
			// explanation: We might be loading images into VRAM. They might still be cached in normal RAM. By doing this, at least on some drivers/hardware, we flush them into VRAM fully.
			extern void RE_GLFinish();
			if (!triedGlFinish) {
				RE_GLFinish();
				triedGlFinish = qtrue;
				gbMemFreeupOccured = qtrue;
				continue;
			}
#endif

			// sigh, dunno what else to try, I guess we'll have to give up and report this as an out-of-mem error...
			//
			// findlabel:  "recovermem"

			Com_Printf(S_COLOR_RED"Z_Malloc(): Failed to alloc %d bytes (TAG_%s) !!!!!\n", iSize, psTagStrings[eTag]);
			Z_Details_f();
			Com_Error(ERR_FATAL,"(Repeat): Z_Malloc(): Failed to alloc %d bytes (TAG_%s) !!!!!", iSize, psTagStrings[eTag]);
			return NULL;
		}
	}




	// Link in
	pMemory->iMagic	= ZONE_MAGIC;
	pMemory->eTag	= eTag;
	pMemory->iSize	= iSize;
	pMemory->pNext  = TheZone.Header.pNext;
	TheZone.Header.pNext = pMemory;
	if (pMemory->pNext)
	{
		pMemory->pNext->pPrev = pMemory;
	}
	pMemory->pPrev = &TheZone.Header;
	//
	// add tail...
	//
	ZoneTailFromHeader(pMemory)->iMagic = ZONE_MAGIC;

	// Update stats...
	//
	TheZone.Stats.iCurrent += iSize;
	TheZone.Stats.iCount++;
	TheZone.Stats.iSizesPerTag	[eTag] += iSize;
	TheZone.Stats.iCountsPerTag	[eTag]++;

	if (TheZone.Stats.iCurrent > TheZone.Stats.iPeak)
	{
		TheZone.Stats.iPeak	= TheZone.Stats.iCurrent;
	}

#ifdef DETAILED_ZONE_DEBUG_CODE
	mapAllocatedZones[pMemory]++;
#endif

	Z_Validate();	// check for corruption

	void *pvReturnMem = &pMemory[1];
	return pvReturnMem;
}


static void Zone_FreeBlock(zoneHeader_t *pMemory)
{
	if (pMemory->eTag != TAG_STATIC)	// belt and braces, should never hit this though
	{
		// Update stats...
		//
		TheZone.Stats.iCount--;
		TheZone.Stats.iCurrent -= pMemory->iSize;
		TheZone.Stats.iSizesPerTag	[pMemory->eTag] -= pMemory->iSize;
		TheZone.Stats.iCountsPerTag	[pMemory->eTag]--;

		// Sanity checks...
		//
		assert(pMemory->pPrev->pNext == pMemory);
		assert(!pMemory->pNext || (pMemory->pNext->pPrev == pMemory));

		// Unlink and free...
		//
		pMemory->pPrev->pNext = pMemory->pNext;
		if(pMemory->pNext)
		{
			pMemory->pNext->pPrev = pMemory->pPrev;
		}
		free (pMemory);


		#ifdef DETAILED_ZONE_DEBUG_CODE
		// this has already been checked for in execution order, but wtf?
		int& iAllocCount = mapAllocatedZones[pMemory];
		if (iAllocCount == 0)
		{
			Com_Error(ERR_FATAL, "Zone_FreeBlock(): Double-freeing block!");
			return;
		}
		iAllocCount--;
		#endif
	}
}

// stats-query function to ask how big a malloc is...
//
int Z_Size(void *pvAddress)
{
	zoneHeader_t *pMemory = ((zoneHeader_t *)pvAddress) - 1;

	if (pMemory->eTag == TAG_STATIC)
	{
		return 0;	// kind of
	}

	if (pMemory->iMagic != ZONE_MAGIC)
	{
		Com_Error(ERR_FATAL, "Z_Size(): Not a valid zone header!");
		return 0;	// won't get here
	}

	return pMemory->iSize;
}

memtag_t Z_Tag(void *pvAddress)
{
	zoneHeader_t *pMemory = ((zoneHeader_t *)pvAddress) - 1;

	return pMemory->eTag;
}


// Frees a block of memory...
//
void Z_Free(void *pvAddress)
{
	if (pvAddress == NULL)	// I've put this in as a safety measure because of some bits of #ifdef BSPC stuff	-Ste.
	{
		//Com_Error(ERR_FATAL, "Z_Free(): NULL arg");
		return;
	}

	zoneHeader_t *pMemory = ((zoneHeader_t *)pvAddress) - 1;

	if (pMemory->eTag == TAG_STATIC)
	{
		return;
	}

	#ifdef DETAILED_ZONE_DEBUG_CODE
	//
	// check this error *before* barfing on bad magics...
	//
	int& iAllocCount = mapAllocatedZones[pMemory];
	if (iAllocCount <= 0)
	{
		Com_Error(ERR_FATAL, "Z_Free(): Block already-freed, or not allocated through Z_Malloc!");
		return;
	}
	#endif

	if (pMemory->iMagic != ZONE_MAGIC)
	{
		Com_Error(ERR_FATAL, "Z_Free(): Corrupt zone header!");
		return;
	}
	if (ZoneTailFromHeader(pMemory)->iMagic != ZONE_MAGIC)
	{
		Com_Error(ERR_FATAL, "Z_Free(): Corrupt zone tail!");
		return;
	}

	Zone_FreeBlock(pMemory);
}

int Z_MemSize(memtag_t eTag)
{
	return TheZone.Stats.iSizesPerTag[eTag];
}

// Frees all blocks with the specified tag...
//
void Z_TagFree(memtag_t eTag)
{
//#ifdef _DEBUG
//	int iZoneBlocks = TheZone.Stats.iCount;
//#endif

	zoneHeader_t *pMemory = TheZone.Header.pNext;
	while (pMemory)
	{
		zoneHeader_t *pNext = pMemory->pNext;
		if ( (eTag == TAG_ALL) || (pMemory->eTag == eTag))
		{
			Zone_FreeBlock(pMemory);
		}
		pMemory = pNext;
	}

// these stupid pragmas don't work here???!?!?!
//
//#ifdef _DEBUG
//#pragma warning( disable : 4189)
//	int iBlocksFreed = iZoneBlocks - TheZone.Stats.iCount;
//#pragma warning( default : 4189)
//#endif
}


void *S_Malloc( int iSize ) {
	return Z_Malloc( iSize, TAG_SMALL );
}


#ifdef DEBUG
static void Z_MemRecoverTest_f(void)
{
	// needs to be in _DEBUG only, not good for final game!
	// fixme: findmeste: Remove this sometime
	//
	int iTotalMalloc = 0;
	while (1)
	{
		int iThisMalloc = 5* (1024 * 1024);
		Z_Malloc(iThisMalloc, TAG_SPECIAL_MEM_TEST, qfalse);	// and lose, just to consume memory
		iTotalMalloc += iThisMalloc;

		if (gbMemFreeupOccured)
			break;
	}

	Z_TagFree(TAG_SPECIAL_MEM_TEST);
}
#endif



// Gives a summary of the zone memory usage

static void Z_Stats_f(void)
{
	Com_Printf("\nThe zone is using %d bytes (%.2fMB) in %d memory blocks\n",
								  TheZone.Stats.iCurrent,
									        (float)TheZone.Stats.iCurrent / 1024.0f / 1024.0f,
													  TheZone.Stats.iCount
				);

	Com_Printf("The zone peaked at %d bytes (%.2fMB)\n",
									TheZone.Stats.iPeak,
									         (float)TheZone.Stats.iPeak / 1024.0f / 1024.0f
				);
}

// Gives a detailed breakdown of the memory blocks in the zone

static void Z_Details_f(void)
{
	Com_Printf("---------------------------------------------------------------------------\n");
	Com_Printf("%20s %9s\n","Zone Tag","Bytes");
	Com_Printf("%20s %9s\n","--------","-----");
	for (int i=0; i<TAG_COUNT; i++)
	{
		int iThisCount = TheZone.Stats.iCountsPerTag[i];
		int iThisSize  = TheZone.Stats.iSizesPerTag	[i];

		if (iThisCount)
		{
			// can you believe that using %2.2f as a format specifier doesn't bloody work?
			//	It ignores the left-hand specifier. Sigh, now I've got to do shit like this...
			//
			float	fSize		= (float)(iThisSize) / 1024.0f / 1024.0f;
			int		iSize		= fSize;
			int		iRemainder 	= 100.0f * (fSize - floorf(fSize));
			Com_Printf("%20s %9d (%2d.%02dMB) in %6d blocks (%9d average)\n",
					    psTagStrings[i],
							  iThisSize,
								iSize,iRemainder,
								           iThisCount, iThisSize / iThisCount
					   );
		}
	}
	Com_Printf("---------------------------------------------------------------------------\n");

	Z_Stats_f();
}

// Shuts down the zone memory system and frees up all memory
void Com_ShutdownZoneMemory(void)
{
	Com_Printf("Shutting down zone memory .....\n");

	Cmd_RemoveCommand("zone_stats");
	Cmd_RemoveCommand("zone_details");

	if(TheZone.Stats.iCount)
	{
		Com_Printf("Automatically freeing %d blocks making up %d bytes\n", TheZone.Stats.iCount, TheZone.Stats.iCurrent);
		Z_TagFree(TAG_ALL);

		assert(!TheZone.Stats.iCount);
		assert(!TheZone.Stats.iCurrent);
	}
}

// Initialises the zone memory system

void Com_InitZoneMemory( void )
{
	Com_Printf("Initialising zone memory .....\n");

	memset(&TheZone, 0, sizeof(TheZone));
	TheZone.Header.iMagic = ZONE_MAGIC;

#ifdef DEBUG
	com_validateZone = Cvar_Get("com_validateZone", "1", 0);
#else
	com_validateZone = Cvar_Get("com_validateZone", "0", 0);
#endif

	Cmd_AddCommand("zone_stats", Z_Stats_f);
	Cmd_AddCommand("zone_details", Z_Details_f);

#ifdef DEBUG
	Cmd_AddCommand("zone_memrecovertest", Z_MemRecoverTest_f);
#endif
}




/*
========================
CopyString

 NOTE:	never write over the memory CopyString returns because
		memory from a memstatic_t might be returned
========================
*/
const char *CopyString( const char *in ) {
	char	*out;

	if (!in[0]) {
		return ((char *)&gEmptyString) + sizeof(zoneHeader_t);
	}
	else if (!in[1]) {
		if (in[0] >= '0' && in[0] <= '9') {
			return ((char *)&gNumberString[in[0]-'0']) + sizeof(zoneHeader_t);
		}
	}

	out = (char *)S_Malloc((int)strlen(in) + 1);
	strcpy (out, in);
	return out;
}

const char *CopyString( const char *in, memtag_t eTag ) {
	char	*out;
	int size = strlen(in) + 1;

	out = (char *)Z_Malloc(size, eTag);
	Q_strncpyz(out, in, size);
	return out;
}

/*
========================
StringPool

Growing pool for allocating immutable C strings in Zone Memory
blockSize should be tuned to balance fragmentation and waste
Strings longer than blockSize can be safely added
========================
*/

struct stringPool_s {
	unsigned int		size;
	unsigned int		tail;
	struct stringPool_s	*next;
	char				buffer[0];
};

stringPool_t *Z_StringPoolNew(unsigned int blockSize, memtag_t eTag) {
	stringPool_t *block = (stringPool_t *)Z_Malloc(offsetof(stringPool_t, buffer) + blockSize, eTag, qfalse);

	block->size = blockSize;
	block->tail = 0;
	block->next = NULL;

	return block;
}

void Z_StringPoolFree(stringPool_t * pool) {
	stringPool_t *block = pool;

	while (block) {
		stringPool_t *nextBlock = block->next;
		Z_Free(block);
		block = nextBlock;
	}
}

const char *Z_StringPoolAdd(stringPool_t * pool, const char * string) {
	stringPool_t *block = pool;
	unsigned int len = strlen(string) + 1;
	unsigned int total = 0;

	while (block->size < block->tail + len) {
		total += block->size;

		if (!block->next) {
			unsigned int size = MAX(len, pool->size);
			memtag_t eTag = Z_Tag(block);
			block->next = Z_StringPoolNew(size, eTag);
		}

		block = block->next;
	}

	memcpy(block->buffer + block->tail, string, len);
	block->tail += len;

	return block->buffer + block->tail - len;
}

/*
==============================================================================

Goals:
	reproducable without history effects -- no out of memory errors on weird map to map changes
	allow restarting of the client without fragmentation
	minimize total pages in use at run time
	minimize total pages needed during load time

  Single block of memory with stack allocators coming from both ends towards the middle.

  One side is designated the temporary memory allocator.

  Temporary memory can be allocated and freed in any order.

  A highwater mark is kept of the most in use at any time.

  When there is no temporary memory allocated, the permanent and temp sides
  can be switched, allowing the already touched temp memory to be used for
  permanent storage.

  Temp memory must never be allocated on two ends at once, or fragmentation
  could occur.

  If we have any in-use temp memory, additional temp allocations must come from
  that side.

  If not, we can choose to make either side the new temp side and push future
  permanent allocations to the other side.  Permanent allocations should be
  kept on the side that has the current greatest wasted highwater mark.

==============================================================================
*/


#define	HUNK_MAGIC	0x89537892u
#define	HUNK_FREE_MAGIC	0x89537893u

typedef struct {
	unsigned	magic;
	int			size;
} hunkHeader_t;

typedef struct {
	int		mark;
	int		permanent;
	int		temp;
	int		tempHighwater;
} hunkUsed_t;

typedef struct hunkblock_s {
	int size;
	byte printed;
	struct hunkblock_s *next;
	char *label;
	char *file;
	int line;
} hunkblock_t;

static	hunkblock_t *hunkblocks;

static	hunkUsed_t	hunk_low, hunk_high;
static	hunkUsed_t	*hunk_permanent, *hunk_temp;

static	byte	*s_hunkData = NULL;
static	int		s_hunkTotal;

static	int		s_zoneTotal;

/*
=================
Com_Meminfo_f
=================
*/
void Com_Meminfo_f( void ) {
//	memblock_t	*block;
//	int			zoneBytes, zoneBlocks;
//	int			smallZoneBytes, smallZoneBlocks;
	int			botlibBytes, rendererBytes;
	int			unused;

//	zoneBytes = 0;
	botlibBytes = 0;
	rendererBytes = 0;
//	zoneBlocks = 0;
/*	for (block = mainzone->blocklist.next ; ; block = block->next) {
		if ( Cmd_Argc() != 1 ) {
			Com_Printf ("block:%p    size:%7i    tag:%3i\n",
				block, block->size, block->tag);
		}
		if ( block->tag ) {
			zoneBytes += block->size;
			zoneBlocks++;
			if ( block->tag == TAG_BOTLIB ) {
				botlibBytes += block->size;
			} else if ( block->tag == TAG_RENDERER ) {
				rendererBytes += block->size;
			}
		}

		if (block->next == &mainzone->blocklist) {
			break;			// all blocks have been hit
		}
		if ( (byte *)block + block->size != (byte *)block->next) {
			Com_Printf ("ERROR: block size does not touch the next block\n");
		}
		if ( block->next->prev != block) {
			Com_Printf ("ERROR: next block doesn't have proper back link\n");
		}
		if ( !block->tag && !block->next->tag ) {
			Com_Printf ("ERROR: two consecutive free blocks\n");
		}
	}
*/
/*
	smallZoneBytes = 0;
	smallZoneBlocks = 0;
	for (block = smallzone->blocklist.next ; ; block = block->next) {
		if ( block->tag ) {
			smallZoneBytes += block->size;
			smallZoneBlocks++;
		}

		if (block->next == &smallzone->blocklist) {
			break;			// all blocks have been hit
		}
	}
*/
	Z_Details_f();

	Com_Printf( "%8i bytes total hunk\n", s_hunkTotal );
	Com_Printf( "%8i bytes total zone\n", s_zoneTotal );
	Com_Printf( "\n" );
	Com_Printf( "%8i low mark\n", hunk_low.mark );
	Com_Printf( "%8i low permanent\n", hunk_low.permanent );
	if ( hunk_low.temp != hunk_low.permanent ) {
		Com_Printf( "%8i low temp\n", hunk_low.temp );
	}
	Com_Printf( "%8i low tempHighwater\n", hunk_low.tempHighwater );
	Com_Printf( "\n" );
	Com_Printf( "%8i high mark\n", hunk_high.mark );
	Com_Printf( "%8i high permanent\n", hunk_high.permanent );
	if ( hunk_high.temp != hunk_high.permanent ) {
		Com_Printf( "%8i high temp\n", hunk_high.temp );
	}
	Com_Printf( "%8i high tempHighwater\n", hunk_high.tempHighwater );
	Com_Printf( "\n" );
	Com_Printf( "%8i total hunk in use\n", hunk_low.permanent + hunk_high.permanent );
	unused = 0;
	if ( hunk_low.tempHighwater > hunk_low.permanent ) {
		unused += hunk_low.tempHighwater - hunk_low.permanent;
	}
	if ( hunk_high.tempHighwater > hunk_high.permanent ) {
		unused += hunk_high.tempHighwater - hunk_high.permanent;
	}
	Com_Printf( "%8i unused highwater\n", unused );
	Com_Printf( "\n" );
//	Com_Printf( "%8i bytes in %i zone blocks\n", zoneBytes, zoneBlocks	);
	Com_Printf( "%8i bytes in dynamic botlib\n", botlibBytes );
	Com_Printf( "%8i bytes in dynamic renderer\n", rendererBytes );
//	Com_Printf( "%8i bytes in dynamic other\n", zoneBytes - ( botlibBytes + rendererBytes ) );
//	Com_Printf( "%8i bytes in small Zone memory\n", smallZoneBytes );
}

static memtag_t hunk_tag;

/*
===============
Com_TouchMemory

Touch all known used data to make sure it is paged in
===============
*/
void Com_TouchMemory( void ) {
	int			start, end;
	int			i, j;
	unsigned	sum;
//	memblock_t	*block;


	Z_Validate();

	start = Sys_Milliseconds();

	sum = 0;

	zoneHeader_t *pMemory = TheZone.Header.pNext;
	while (pMemory)
	{
		byte *pMem = (byte *) &pMemory[1];
		j = pMemory->iSize >> 2;
		for (i=0; i<j; i+=64){
			sum += ((volatile int*)pMem)[i];
		}

		pMemory = pMemory->pNext;
	}

	if(!com_hunkDynamic->integer) {
		j = hunk_low.permanent >> 2;
		for ( i = 0 ; i < j ; i+=64 ) {			// only need to touch each page
			sum += ((volatile int *)s_hunkData)[i];
		}

		i = ( s_hunkTotal - hunk_high.permanent ) >> 2;
		j = hunk_high.permanent >> 2;
		for (  ; i < j ; i+=64 ) {			// only need to touch each page
			sum += ((volatile int *)s_hunkData)[i];
		}
	}

/*	for (block = mainzone->blocklist.next ; ; block = block->next) {
		if ( block->tag ) {
			j = block->size >> 2;
			for ( i = 0 ; i < j ; i+=64 ) {				// only need to touch each page
				sum += ((volatile int *)block)[i];
			}
		}
		if ( block->next == &mainzone->blocklist ) {
			break;			// all blocks have been hit
		}
	}
*/
	end = Sys_Milliseconds();

	Com_DPrintf( "Com_TouchMemory: %i msec\n", end - start );
}




/*
=================
Hunk_Log
=================
*/
void Hunk_Log( void) {
	hunkblock_t	*block;
	char		buf[4096];
	int size, numBlocks;

	if (logfile <= 0 || !FS_Initialized())
		return;
	size = 0;
	numBlocks = 0;
	Com_sprintf(buf, sizeof(buf), "\r\n================\r\nHunk log\r\n================\r\n");
	FS_Write(buf, (int)strlen(buf), logfile);
	for (block = hunkblocks ; block; block = block->next) {
#ifdef HUNK_DEBUG
 		Com_sprintf(buf, sizeof(buf), "size\t%8d\t%s\tline\t%d\t(%s)\r\n", block->size, block->file, block->line, block->label);
		FS_Write(buf, (int)strlen(buf), logfile);
#endif
		size += block->size;
		numBlocks++;
	}
	Com_sprintf(buf, sizeof(buf), "%d Hunk memory\r\n", size);
	FS_Write(buf, (int)strlen(buf), logfile);
	Com_sprintf(buf, sizeof(buf), "%d hunk blocks\r\n", numBlocks);
	FS_Write(buf, (int)strlen(buf), logfile);
}

/*
=================
Hunk_SmallLog
=================
*/
void Hunk_SmallLog( void) {
	hunkblock_t	*block, *block2;
	char		buf[4096];
	int size, locsize, numBlocks;

	if (logfile <= 0 || !FS_Initialized())
		return;
	for (block = hunkblocks ; block; block = block->next) {
		block->printed = qfalse;
	}
	size = 0;
	numBlocks = 0;
	Com_sprintf(buf, sizeof(buf), "\r\n================\r\nHunk Small log\r\n================\r\n");
	FS_Write(buf, (int)strlen(buf), logfile);
	for (block = hunkblocks; block; block = block->next) {
		if (block->printed) {
			continue;
		}
		locsize = block->size;
		for (block2 = block->next; block2; block2 = block2->next) {
			if (block->line != block2->line) {
				continue;
			}
			if (Q_stricmp(block->file, block2->file)) {
				continue;
			}
			size += block2->size;
			locsize += block2->size;
			block2->printed = qtrue;
		}
#ifdef HUNK_DEBUG
		Com_sprintf(buf, sizeof(buf), "size = %8d: %s, line: %d (%s)\r\n", locsize, block->file, block->line, block->label);
		FS_Write(buf, (int)strlen(buf), logfile);
#endif
		size += block->size;
		numBlocks++;
	}
	Com_sprintf(buf, sizeof(buf), "%d Hunk memory\r\n", size);
	FS_Write(buf, (int)strlen(buf), logfile);
	Com_sprintf(buf, sizeof(buf), "%d hunk blocks\r\n", numBlocks);
	FS_Write(buf, (int)strlen(buf), logfile);
}

/*
=================
Com_InitZoneMemory
=================
*/
void Com_InitHunkMemory( void ) {
	cvar_t	*cv;
	int nMinAlloc;

	// make sure the file system has allocated and "not" freed any temp blocks
	// this allows the config and product id files ( journal files too ) to be loaded
	// by the file system without redunant routines in the file system utilizing different
	// memory systems
	if (FS_LoadStack() != 0) {
		Com_Error( ERR_FATAL, "Hunk initialization failed. File system load stack not zero");
	}

	com_hunkDynamic = Cvar_Get("com_hunkDynamic", "1", CVAR_LATCH | CVAR_ARCHIVE | CVAR_GLOBAL);

	if (com_hunkDynamic->integer) {

		hunk_tag = TAG_HUNK_MARK1;
		Hunk_Clear();
	}
	else {


		// allocate the stack based hunk allocator
#ifdef DEDICATED
		cv = Cvar_Get("com_hunkMegs", DEF_COMHUNKMEGS_DEDICATED, CVAR_LATCH | CVAR_ARCHIVE | CVAR_GLOBAL);
#else
		cv = Cvar_Get("com_hunkMegs", DEF_COMHUNKMEGS, CVAR_LATCH | CVAR_ARCHIVE | CVAR_GLOBAL);
#endif
		// if we are not dedicated min allocation is 56, otherwise min is 1
		if (com_dedicated && com_dedicated->integer) {
			nMinAlloc = MIN_DEDICATED_COMHUNKMEGS;
		}
		else {
			nMinAlloc = MIN_COMHUNKMEGS;
		}

		if (cv->integer < nMinAlloc) {
			s_hunkTotal = 1024 * 1024 * nMinAlloc;
			if (com_dedicated && com_dedicated->integer) {
				Com_Printf("Minimum com_hunkMegs for a dedicated server is %i, allocating %i megs.\n",
					nMinAlloc, s_hunkTotal / (1024 * 1024));
			}
			else {
				Com_Printf("Minimum com_hunkMegs is %i, allocating %i megs.\n",
					nMinAlloc, s_hunkTotal / (1024 * 1024));
			}
		}
		else {
			s_hunkTotal = cv->integer * 1024 * 1024;
		}


		// bk001205 - was malloc
		s_hunkData = (unsigned char*)calloc(s_hunkTotal + 31, 1);
		if (!s_hunkData) {
			Com_Error(ERR_FATAL, "Hunk data failed to allocate %i megs. Set a higher com_hunkMegs value.", s_hunkTotal / (1024 * 1024));
		}
		// cacheline align
		s_hunkData = (byte*)(((intptr_t)s_hunkData + 31) & ~31);

		Hunk_Clear();

		Cmd_AddCommand("meminfo", Com_Meminfo_f);
#ifdef HUNK_DEBUG
		Cmd_AddCommand("hunklog", Hunk_Log);
		Cmd_AddCommand("hunksmalllog", Hunk_SmallLog);
#endif
	}
}

void Com_ShutdownHunkMemory(void)
{
	//Er, ok. Clear it then I guess.
	Z_TagFree(TAG_HUNK_MARK1);
	Z_TagFree(TAG_HUNK_MARK2);
}

/*
====================
Hunk_MemoryRemaining
====================
*/
int	Hunk_MemoryRemaining( void ) {
	if (com_hunkDynamic->integer) {
		return INT_MAX; // 4000000; // we can't give back that fake value like jka cuz cgame actually still tracks this value. so give back a high value.
		//return (64 * 1024 * 1024) - (Z_MemSize(TAG_HUNK_MARK1) + Z_MemSize(TAG_HUNK_MARK2));	//Yeah. Whatever. We've got no size now.
	}
	else {
		int		low, high;

		low = hunk_low.permanent > hunk_low.temp ? hunk_low.permanent : hunk_low.temp;
		high = hunk_high.permanent > hunk_high.temp ? hunk_high.permanent : hunk_high.temp;

		return s_hunkTotal - (low + high);
	}
}

/*
===================
Hunk_SetMark

The server calls this after the level and game VM have been loaded
===================
*/
void Hunk_SetMark( void ) {
	if (com_hunkDynamic->integer) {
		hunk_tag = TAG_HUNK_MARK2;
	}
	else {
		hunk_low.mark = hunk_low.permanent;
		hunk_high.mark = hunk_high.permanent;
	}
}

/*
=================
Hunk_ClearToMark

The client calls this before starting a vid_restart or snd_restart
=================
*/
void Hunk_ClearToMark( void ) {
	if (com_hunkDynamic->integer) {
		assert(hunk_tag == TAG_HUNK_MARK2); //if this is not true then no mark has been made
		Z_TagFree(TAG_HUNK_MARK2);
	}
	else {
		hunk_low.permanent = hunk_low.temp = hunk_low.mark;
		hunk_high.permanent = hunk_high.temp = hunk_high.mark;
	}
}

/*
=================
Hunk_CheckMark
=================
*/
qboolean Hunk_CheckMark( void ) {
	if (com_hunkDynamic->integer) {
		if (hunk_tag != TAG_HUNK_MARK1)
		{
			return qtrue;
		}
	}
	else {
		if (hunk_low.mark || hunk_high.mark) {
			return qtrue;
		}
	}
	return qfalse;
}

void CL_ShutdownCGame( void );
void CL_ShutdownUI( void );
void SV_ShutdownGameProgs( void );

/*
=================
Hunk_Clear

The server calls this before shutting down or loading a new map
=================
*/
void Hunk_Clear( void ) {

#ifndef DEDICATED
	CL_ShutdownCGame();
	CL_ShutdownUI();
#endif
	SV_ShutdownGameProgs();
#ifndef DEDICATED
	CIN_CloseAllVideos();
#endif

	if (com_hunkDynamic->integer) {
		hunk_tag = TAG_HUNK_MARK1;
		Z_TagFree(TAG_HUNK_MARK1);
		Z_TagFree(TAG_HUNK_MARK2);
	}
	else {
		hunk_low.mark = 0;
		hunk_low.permanent = 0;
		hunk_low.temp = 0;
		hunk_low.tempHighwater = 0;

		hunk_high.mark = 0;
		hunk_high.permanent = 0;
		hunk_high.temp = 0;
		hunk_high.tempHighwater = 0;

		hunk_permanent = &hunk_low;
		hunk_temp = &hunk_high;
	}

	Com_DPrintf( "Hunk_Clear: reset the hunk ok\n" );
	VM_Clear();
#ifdef HUNK_DEBUG
	hunkblocks = NULL;
#endif
}

static void Hunk_SwapBanks( void ) {
	hunkUsed_t	*swap;

	// can't swap banks if there is any temp already allocated
	if ( hunk_temp->temp != hunk_temp->permanent ) {
		return;
	}

	// if we have a larger highwater mark on this side, start making
	// our permanent allocations here and use the other side for temp
	if ( hunk_temp->tempHighwater - hunk_temp->permanent >
		hunk_permanent->tempHighwater - hunk_permanent->permanent ) {
		swap = hunk_temp;
		hunk_temp = hunk_permanent;
		hunk_permanent = swap;
	}
}

/*
=================
Hunk_Alloc

Allocate permanent (until the hunk is cleared) memory
=================
*/
#ifdef HUNK_DEBUG
void *Hunk_AllocDebug( int size, ha_pref preference, char *label, char *file, int line ) {
#else
void *Hunk_Alloc( int size, ha_pref preference ) {
#endif

	if (com_hunkDynamic->integer) {
		return Z_Malloc(size, hunk_tag, qtrue);
	}
	else {

		void* buf;

		if (s_hunkData == NULL)
		{
			Com_Error(ERR_FATAL, "Hunk_Alloc: Hunk memory system not initialized");
		}

		// can't do preference if there is any temp allocated
		if (preference == h_dontcare || hunk_temp->temp != hunk_temp->permanent) {
			Hunk_SwapBanks();
		}
		else {
			if (preference == h_low && hunk_permanent != &hunk_low) {
				Hunk_SwapBanks();
			}
			else if (preference == h_high && hunk_permanent != &hunk_high) {
				Hunk_SwapBanks();
			}
		}

#ifdef HUNK_DEBUG
		size += sizeof(hunkblock_t);
#endif

		// round to cacheline
		size = (size + 31) & ~31;

		if (hunk_low.temp + hunk_high.temp + size > s_hunkTotal) {
#ifdef HUNK_DEBUG
			Hunk_Log();
			Hunk_SmallLog();
#endif
			Com_Error(ERR_DROP, "Hunk_Alloc failed on %i. Set a higher com_hunkMegs value.", size);
		}

		if (hunk_permanent == &hunk_low) {
			buf = (void*)(s_hunkData + hunk_permanent->permanent);
			hunk_permanent->permanent += size;
		}
		else {
			hunk_permanent->permanent += size;
			buf = (void*)(s_hunkData + s_hunkTotal - hunk_permanent->permanent);
		}

		hunk_permanent->temp = hunk_permanent->permanent;

		Com_Memset(buf, 0, size);

#ifdef HUNK_DEBUG
		{
			hunkblock_t* block;

			block = (hunkblock_t*)buf;
			block->size = size - sizeof(hunkblock_t);
			block->file = file;
			block->label = label;
			block->line = line;
			block->next = hunkblocks;
			hunkblocks = block;
			buf = ((byte*)buf) + sizeof(hunkblock_t);
		}
#endif
		return buf;

	}
}

/*
=================
Hunk_AllocateTempMemory

This is used by the file loading system.
Multiple files can be loaded in temporary memory.
When the files-in-use count reaches zero, all temp memory will be deleted
=================
*/
void *Hunk_AllocateTempMemory( int size ) {

	// return a Z_Malloc'd block if the hunk has not been initialized
	// this allows the config and product id files ( journal files too ) to be loaded
	// by the file system without redunant routines in the file system utilizing different
	// memory systems
	if (!com_hunkDynamic && s_hunkData == NULL)
	{
		return Z_Malloc(size, TAG_HUNK, qtrue);
	}

	if (com_hunkDynamic->integer) {
		// don't bother clearing, because we are going to load a file over it
		return Z_Malloc(size, TAG_TEMP_HUNKALLOC, qfalse);
	}
	else {

		void		*buf;
		hunkHeader_t	*hdr;

		Hunk_SwapBanks();

		size = sizeof( hunkHeader_t ) + PAD(size, 4);

		if ( hunk_temp->temp + hunk_permanent->permanent + size > s_hunkTotal ) {
			Com_Error( ERR_DROP, "Hunk_AllocateTempMemory: failed on %i. Set a higher com_hunkMegs value.", size );
		}

		if ( hunk_temp == &hunk_low ) {
			buf = (void *)(s_hunkData + hunk_temp->temp);
			hunk_temp->temp += size;
		} else {
			hunk_temp->temp += size;
			buf = (void *)(s_hunkData + s_hunkTotal - hunk_temp->temp );
		}

		if ( hunk_temp->temp > hunk_temp->tempHighwater ) {
			hunk_temp->tempHighwater = hunk_temp->temp;
		}

		hdr = (hunkHeader_t *)buf;
		buf = (void *)(hdr+1);

		hdr->magic = HUNK_MAGIC;
		hdr->size = size;

		// don't bother clearing, because we are going to load a file over it
		return buf;
	}
}


/*
==================
Hunk_FreeTempMemory
==================
*/
void Hunk_FreeTempMemory( void *buf ) {

	// free with Z_Free if the hunk has not been initialized
	// this allows the config and product id files ( journal files too ) to be loaded
	// by the file system without redunant routines in the file system utilizing different
	// memory systems
	if (!com_hunkDynamic && s_hunkData == NULL)
	{
		Z_Free(buf);
		return;
	}

	if (com_hunkDynamic->integer) {
		Z_Free(buf);
	}
	else {
		hunkHeader_t	*hdr;

		hdr = ( (hunkHeader_t *)buf ) - 1;
		if ( hdr->magic != HUNK_MAGIC ) {
			Com_Error( ERR_FATAL, "Hunk_FreeTempMemory: bad magic" );
		}

		hdr->magic = HUNK_FREE_MAGIC;

		// this only works if the files are freed in stack order,
		// otherwise the memory will stay around until Hunk_ClearTempMemory
		if ( hunk_temp == &hunk_low ) {
			if ( hdr == (void *)(s_hunkData + hunk_temp->temp - hdr->size ) ) {
				hunk_temp->temp -= hdr->size;
			} else {
				Com_Printf( "Hunk_FreeTempMemory: not the final block\n" );
			}
		} else {
			if ( hdr == (void *)(s_hunkData + s_hunkTotal - hunk_temp->temp ) ) {
				hunk_temp->temp -= hdr->size;
			} else {
				Com_Printf( "Hunk_FreeTempMemory: not the final block\n" );
			}
		}
	}
}


/*
=================
Hunk_ClearTempMemory

The temp space is no longer needed.  If we have left more
touched but unused memory on this side, have future
permanent allocs use this side.
=================
*/
void Hunk_ClearTempMemory( void ) {
	if (com_hunkDynamic && com_hunkDynamic->integer) {
		Z_TagFree(TAG_TEMP_HUNKALLOC);
	}
	else {
		if (s_hunkData != NULL) {
			hunk_temp->temp = hunk_temp->permanent;
		}
	}
}

/*
=================
Hunk_Trash
=================
*/
void Hunk_Trash( void ) {
	return;
#if 0
	int length, i, rnd;
	char *buf, value;

	if ( s_hunkData == NULL )
		return;

#ifdef DEBUG
	Com_Error(ERR_DROP, "hunk trashed");
	return;
#endif

	Cvar_Set("com_jp", "1");
	Hunk_SwapBanks();

	if ( hunk_permanent == &hunk_low ) {
		buf = (char *)(s_hunkData + hunk_permanent->permanent);
	} else {
		buf = (char *)(s_hunkData + s_hunkTotal - hunk_permanent->permanent );
	}
	length = hunk_permanent->permanent;

	if (length > 0x7FFFF) {
		//randomly trash data within buf
		rnd = random() * (length - 0x7FFFF);
		value = 31;
		for (i = 0; i < 0x7FFFF; i++) {
			value *= 109;
			buf[rnd+i] ^= value;
		}
	}
#endif
}

/*
===================================================================

EVENTS AND JOURNALING

In addition to these events, .cfg files are also copied to the
journaled file
===================================================================
*/

// bk001129 - here we go again: upped from 64
#define	MAX_PUSHED_EVENTS	            256
// bk001129 - init, also static
static int		com_pushedEventsHead = 0;
static int             com_pushedEventsTail = 0;
// bk001129 - static
static sysEvent_t	com_pushedEvents[MAX_PUSHED_EVENTS];

/*
=================
Com_InitJournaling
=================
*/
void Com_InitJournaling( void ) {
	Com_StartupVariable( "journal" );
	com_journal = Cvar_Get ("journal", "0", CVAR_INIT);
	if ( !com_journal->integer ) {
		return;
	}

	if ( com_journal->integer == 1 ) {
		Com_Printf( "Journaling events\n");
		com_journalFile = FS_FOpenFileWrite( "journal.dat" );
		com_journalDataFile = FS_FOpenFileWrite( "journaldata.dat" );
	} else if ( com_journal->integer == 2 ) {
		Com_Printf( "Replaying journaled events\n");
		FS_FOpenFileRead( "journal.dat", &com_journalFile, qtrue );
		FS_FOpenFileRead( "journaldata.dat", &com_journalDataFile, qtrue );
	}

	if ( !com_journalFile || !com_journalDataFile ) {
		Cvar_Set( "com_journal", "0" );
		com_journalFile = 0;
		com_journalDataFile = 0;
		Com_Printf( "Couldn't open journal files\n" );
	}
}

/*
=================
Com_GetRealEvent
=================
*/
sysEvent_t	Com_GetRealEvent( void ) {
	int			r;
	sysEvent_t	ev;

	// either get an event from the system or the journal file
	if ( com_journal->integer == 2 ) {
		r = FS_Read( &ev, sizeof(ev), com_journalFile );
		if ( r != sizeof(ev) ) {
			Com_Error( ERR_FATAL, "Error reading from journal file" );
		}
		if ( ev.evPtrLength ) {
			ev.evPtr = Z_Malloc( ev.evPtrLength, TAG_EVENT, qtrue );
			r = FS_Read( ev.evPtr, ev.evPtrLength, com_journalFile );
			if ( r != ev.evPtrLength ) {
				Com_Error( ERR_FATAL, "Error reading from journal file" );
			}
		}
	} else {
		ev = Sys_GetEvent();

		// write the journal value out if needed
		if ( com_journal->integer == 1 ) {
			r = FS_Write( &ev, sizeof(ev), com_journalFile );
			if ( r != sizeof(ev) ) {
				Com_Error( ERR_FATAL, "Error writing to journal file" );
			}
			if ( ev.evPtrLength ) {
				r = FS_Write( ev.evPtr, ev.evPtrLength, com_journalFile );
				if ( r != ev.evPtrLength ) {
					Com_Error( ERR_FATAL, "Error writing to journal file" );
				}
			}
		}
	}

	return ev;
}


/*
=================
Com_InitPushEvent
=================
*/
// bk001129 - added
void Com_InitPushEvent( void ) {
  // clear the static buffer array
  // this requires SE_NONE to be accepted as a valid but NOP event
  memset( com_pushedEvents, 0, sizeof(com_pushedEvents) );
  // reset counters while we are at it
  // beware: GetEvent might still return an SE_NONE from the buffer
  com_pushedEventsHead = 0;
  com_pushedEventsTail = 0;
}


/*
=================
Com_PushEvent
=================
*/
std::mutex pushLock;
void Com_PushEvent( sysEvent_t *event ) {
	std::lock_guard<std::mutex> l(pushLock);
	sysEvent_t		*ev;
	static int printedWarning = 0; // bk001129 - init, bk001204 - explicit int

	ev = &com_pushedEvents[ com_pushedEventsHead & (MAX_PUSHED_EVENTS-1) ];

	if ( com_pushedEventsHead - com_pushedEventsTail >= MAX_PUSHED_EVENTS ) {

		// don't print the warning constantly, or it can give time for more...
		if ( !printedWarning ) {
			printedWarning = qtrue;
			Com_Printf( "WARNING: Com_PushEvent overflow\n" );
		}

		if ( ev->evPtr ) {
			Z_Free( ev->evPtr );
		}
		com_pushedEventsTail++;
	} else {
		printedWarning = qfalse;
	}

	*ev = *event;
	com_pushedEventsHead++;
}

/*
=================
Com_GetEvent
=================
*/
sysEvent_t	Com_GetEvent( void ) {
	{
		std::lock_guard<std::mutex> l(pushLock);
		if (com_pushedEventsHead > com_pushedEventsTail) {
			com_pushedEventsTail++;
			return com_pushedEvents[(com_pushedEventsTail - 1) & (MAX_PUSHED_EVENTS - 1)];
		}
	}
	return Com_GetRealEvent();
}

/*
=================
Com_RunAndTimeServerPacket
=================
*/
void Com_RunAndTimeServerPacket( netadr_t *evFrom, msg_t *buf ) {
	int		t1, t2, msec;

	t1 = 0;

	if ( com_speeds->integer ) {
		t1 = Sys_Milliseconds ();
	}

	SV_PacketEvent( *evFrom, buf );

	if ( com_speeds->integer ) {
		t2 = Sys_Milliseconds ();
		msec = t2 - t1;
		if ( com_speeds->integer == 3 ) {
			Com_Printf( "SV_PacketEvent time: %i\n", msec );
		}
	}
}

/*
=================
Com_EventLoop

Returns last event time
=================
*/
int Com_EventLoop( void ) {
	sysEvent_t	ev;
	netadr_t	evFrom;
	byte		bufData[MAX_MSGLEN];
	msg_t		buf;

	MSG_Init( &buf, bufData, sizeof( bufData ) );

	while ( 1 ) {
		ev = Com_GetEvent();

		// if no more events are available
		if ( ev.evType == SE_NONE ) {
			// manually send packet events for the loopback channel
			while ( NET_GetLoopPacket( NS_CLIENT, &evFrom, &buf ) ) {
				CL_PacketEvent( evFrom, &buf );
			}

			while ( NET_GetLoopPacket( NS_SERVER, &evFrom, &buf ) ) {
				// if the server just shut down, flush the events
				if ( com_sv_running->integer ) {
					Com_RunAndTimeServerPacket( &evFrom, &buf );
				}
			}

			return ev.evTime;
		}


		switch ( ev.evType ) {
		default:
		  // bk001129 - was ev.evTime
			Com_Error( ERR_FATAL, "Com_EventLoop: bad event type %i", ev.evType );
			break;
		case SE_NONE:
			break;
		case SE_KEY:
			CL_KeyEvent( ev.evValue, (qboolean)ev.evValue2, ev.evTime );
			break;
		case SE_CHAR:
			CL_CharEvent( ev.evValue );
			break;
		case SE_MOUSE:
			CL_MouseEvent( ev.evValue, ev.evValue2, ev.evTime );
			break;
		case SE_MOUSEINACTIVE:
			CL_MouseInactiveEvent( ev.evValue, ev.evValue2, ev.evTime );
			break;
		case SE_JOYSTICK_AXIS:
			CL_JoystickEvent( ev.evValue, ev.evValue2, ev.evTime );
			break;
		case SE_CONSOLE:
			if ( ((char *)ev.evPtr)[0] == '\\' || ((char *)ev.evPtr)[0] == '/' )
			{
				Cbuf_AddText( (char *)ev.evPtr+1 );
			}
			else
			{
				Cbuf_AddText( (char *)ev.evPtr );
			}
			Cbuf_AddText( "\n" );
			break;
#ifdef ASYNCIO
		case SE_AIO_FCLOSE:
		{
			extern void	FS_FCloseAio(int handle);
			if (com_developer->integer > 1) {
				Com_Printf("Async file close cleanup event is being handled ... ");
			}
			FS_FCloseAio(ev.evValue);
			if (com_developer->integer > 1) {
				Com_Printf("done\n");
			}
			break;
		}
#endif
		}

		// free any block data
		if ( ev.evPtr ) {
			Z_Free( ev.evPtr );
		}
	}

	return 0;	// never reached
}

/*
================
Com_Milliseconds

Can be used for profiling, but will be journaled accurately
================
*/
int Com_Milliseconds (void) {
	sysEvent_t	ev;

	// get events and push them until we get a null event with the current time
	do {

		ev = Com_GetRealEvent();
		if ( ev.evType != SE_NONE ) {
			Com_PushEvent( &ev );
		}
	} while ( ev.evType != SE_NONE );

	return ev.evTime;
}

//============================================================================

/*
=============
Com_Error_f

Just throw a fatal error to
test error shutdown procedures
=============
*/
static void Com_Error_f (void) {
	if ( Cmd_Argc() > 1 ) {
		Com_Error( ERR_DROP, "Testing drop error" );
	} else {
		Com_Error( ERR_FATAL, "Testing fatal error" );
	}
}


/*
=============
Com_Freeze_f

Just freeze in place for a given number of seconds to test
error recovery
=============
*/
static void Com_Freeze_f (void) {
	float	s;
	int		start, now;

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "freeze <seconds>\n" );
		return;
	}
	s = atof( Cmd_Argv(1) );

	start = Com_Milliseconds();

	while ( 1 ) {
		now = Com_Milliseconds();
		if ( ( now - start ) * 0.001f > s ) {
			break;
		}
	}
}

/*
=============
Com_Uptime_f
=============
*/
static void Com_Uptime_f (void) {
	qtime_t	t;
	int		days, hours, minutes, seconds;

	seconds = Com_RealTime(&t) - com_initTime;

	Com_Printf("%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);

	minutes = seconds / 60;
	hours = minutes / 60;
	days = hours / 24;

	seconds %= 60;
	minutes %= 60;
	hours %= 24;

	Com_Printf(" up");

	if (days > 0) {
		Com_Printf(" %d day%s", days, days == 1 ? "" : "s");
	}
	if (hours > 0) {
		Com_Printf(" %d hour%s", hours, hours == 1 ? "" : "s");
	}
	if (minutes > 0) {
		Com_Printf(" %d minute%s", minutes, minutes == 1 ? "" : "s");
	}
	Com_Printf(" %d second%s", seconds, seconds == 1 ? "" : "s");
	Com_Printf("\n");
}

#ifdef MEM_DEBUG
	void SH_Register(void);
#endif

/*
=================
Com_Init
=================
*/

void Com_Init( char *commandLine ) {
	char	*s;
	unsigned int		randomseed;

	Com_Printf( "%s %s %s\n", Q3_VERSION, PLATFORM_STRING, __DATE__ );

	if (setjmp(abortframe) > 0) {
		Sys_Error("Error during initialization\n");
	}

	com_initTime = Com_RealTime(NULL);

	MSG_BuildExtensionNodes();

	// multiprotocol support
	// startup will be UNDEFINED
	MV_SetCurrentGameversion(VERSION_UNDEF);

	// bk001129 - do this before anything else decides to push events
	Com_InitPushEvent();

	Com_InitZoneMemory();
	Cvar_Init ();

	// prepare enough of the subsystems to handle
	// cvar and command buffer management
	Com_ParseCommandLine( commandLine );

//	Swap_Init ();
	Cbuf_Init ();

	Cmd_Init ();

	DB_Init(); // MariaDB initialization

	// override anything from the config files with command line args
	Com_StartupVariable( NULL );

	// get the developer cvar set as early as possible
	Com_StartupVariable( "developer" );

	// done early so bind command exists
	CL_InitKeyCommands();

	// before FS_InitFilesystem() so that ip_socket
	// fd is lower than 1024 when there is a lot of pk3 files
	NET_Init();
	FS_InitFilesystem ();

	Com_InitJournaling();

	Cbuf_AddText ("exec mpdefault.cfg\n");

	// skip the jk2mpconfig.cfg if "safe" is on the command line
	if ( !Com_SafeMode() ) {
#ifdef DEDICATED
		Cbuf_AddText ("exec eternaljk2mvserver.cfg\n");
#else
		Cbuf_AddText ("exec eternaljk2mv.cfg\n");
		Cbuf_AddText("exec eternaljk2mvglobal.cfg\n");
#endif
	}

	Cbuf_AddText ("exec autoexec.cfg\n");

	Cbuf_Execute ();

	// override anything from the config files with command line args
	Com_StartupVariable( NULL );

	// get dedicated here for proper hunk megs initialization
#ifdef DEDICATED
	com_dedicated = Cvar_Get ("dedicated", "2", CVAR_ROM);
#else
	com_dedicated = Cvar_Get ("dedicated", "0", CVAR_LATCH);
#endif
	// allocate the stack based hunk allocator
	Com_InitHunkMemory();

	// if any archived cvars are modified after this, we will trigger a writing
	// of the config file
	cvar_modifiedFlags &= ~CVAR_ARCHIVE;

	//
	// init commands and vars
	//
	Cvar_Get("protocol", "16", CVAR_SERVERINFO | CVAR_ROM);

	com_blood = Cvar_Get("com_blood", "1", CVAR_ARCHIVE | CVAR_GLOBAL);

	com_developer = Cvar_Get ("developer", "0", CVAR_TEMP );
	com_logfile = Cvar_Get ("logfile", "0", CVAR_TEMP );

	com_timescale = Cvar_Get ("timescale", "1", CVAR_CHEAT | CVAR_SYSTEMINFO );
	//com_sv_maxPacketUserCmds = Cvar_Get ("sv_maxPacketUserCmds", "32", CVAR_ROM | CVAR_SYSTEMINFO );
	com_fixedtime = Cvar_Get ("fixedtime", "0", CVAR_CHEAT);
	com_showtrace = Cvar_Get ("com_showtrace", "0", CVAR_CHEAT);
	com_viewlog = Cvar_Get( "viewlog", "0", CVAR_CHEAT );
	com_speeds = Cvar_Get ("com_speeds", "0", 0);
	com_timedemo = Cvar_Get ("timedemo", "0", 0);
	com_cameraMode = Cvar_Get ("com_cameraMode", "0", CVAR_CHEAT);
	com_debugMessage = Cvar_Get ("com_debugMessage", "0", CVAR_TEMP);
	com_basePathLibraries = Cvar_Get ("com_basePathLibraries", "7", CVAR_INIT | CVAR_VM_NOWRITE);
	mg_loglevel = Cvar_Get ("mg_loglevel", "0", CVAR_TEMP);

#ifdef _WIN32
	com_affinity = Cvar_Get("com_affinity", "0", 0);
	com_priority = Cvar_Get("com_priority", "-1", CVAR_ARCHIVE|CVAR_NORESTART); //duno, -1 = do nothing, 1 = low priority, 2 = normal priority, 3 = high priority? i guess??
#endif

	cl_paused = Cvar_Get ("cl_paused", "0", CVAR_ROM);
	sv_paused = Cvar_Get ("sv_paused", "0", CVAR_ROM);
	com_sv_running = Cvar_Get ("sv_running", "0", CVAR_ROM);
	com_cl_running = Cvar_Get ("cl_running", "0", CVAR_ROM);
	com_buildScript = Cvar_Get( "com_buildScript", "0", 0 );
	com_busyWait = Cvar_Get("com_busyWait", "0", CVAR_ARCHIVE | CVAR_GLOBAL);
	com_silentScreenshots = Cvar_Get("com_silentScreenshots", "0", CVAR_ARCHIVE | CVAR_GLOBAL);
	com_randomFixes = Cvar_Get("com_randomFixes", "1", CVAR_ARCHIVE | CVAR_GLOBAL);

	com_introPlayed = Cvar_Get("com_introplayed", "0", CVAR_ARCHIVE | CVAR_GLOBAL);

	Cvar_Get ("com_othertasks", "0", CVAR_ROM );
	Cvar_Get("com_ignoreothertasks", "0", CVAR_ARCHIVE | CVAR_GLOBAL);

	com_renderfps = Cvar_Get("com_renderfps", "0", CVAR_ARCHIVE);
	cl_commandsize = Cvar_Get("cl_commandsize", "512", CVAR_ARCHIVE);//Loda - FPS UNLOCK ENGINE

	com_cool_apiFeatures = Cvar_Get("cool_apiFeatures", va("%d", supportedCoolApiFeatures), CVAR_INIT | CVAR_VM_NOWRITE);
	// 2024-09-25 bump to 2: CG/G_COOL_API_DB_AddRequestTyped
	// 2024-09-25 bump to 3: Prepared statements and such
#ifdef USE_MARIADB
	com_cool_apiDBVersion = Cvar_Get("cool_apiDBVersion", "3", CVAR_INIT | CVAR_VM_NOWRITE);
#else
	com_cool_apiDBVersion = Cvar_Get("cool_apiDBVersion", "0", CVAR_INIT | CVAR_VM_NOWRITE);
#endif
	com_cool_apiJKAVersion = Cvar_Get("cool_apiJKAVersion", "1", CVAR_INIT | CVAR_VM_NOWRITE);
	com_cool_apiUserCmdStoreVersion = Cvar_Get("cool_apiUserCmdStoreVersion", "1", CVAR_INIT | CVAR_VM_NOWRITE);
	com_cool_supportedCoolApiVMFeatures = Cvar_Get("com_cool_supportedCoolApiVMFeatures", va("%d", supportedCoolApiVMFeatures), CVAR_INIT | CVAR_VM_NOWRITE);

	mv_apienabled = Cvar_Get("mv_apienabled", XSTR(MV_APILEVEL), CVAR_INIT | CVAR_VM_NOWRITE);
	com_timestamps = Cvar_Get("com_timestamps", "1", CVAR_ARCHIVE);

	if ( com_dedicated->integer ) {
		if ( !com_viewlog->integer ) {
			Cvar_Set( "viewlog", "1" );
		}
	}

	if ( com_developer && com_developer->integer ) {
		Cmd_AddCommand ("error", Com_Error_f);
		Cmd_AddCommand ("freeze", Com_Freeze_f);
	}
	Cmd_AddCommand ("quit", Com_Quit_f);
	Cmd_AddCommand ("exit", Com_Quit_f);
	Cmd_AddCommand ("changeVectors", MSG_ReportChangeVectors_f );
	Cmd_AddCommand ("writeconfig", Com_WriteConfig_f );
	Cmd_AddCommand ("writeconfigDiff", Com_WriteConfigDiff_f );
	Cmd_AddCommand ("writeconfigDiffRealtime", Com_WriteConfigDiffRealtime_f);
	Cmd_SetCommandCompletionFunc( "writeconfig", Cmd_CompleteCfgName );
	Cmd_AddCommand ("uptime", Com_Uptime_f );

	s = va("%s %s %s", Q3_VERSION, PLATFORM_STRING, __DATE__ );
	com_version = Cvar_Get ("version", s, CVAR_ROM | CVAR_SERVERINFO );

	SP_Init();
	SE_Init();
	Sys_Init();
	NET_HTTP_Init();

	randomseed = 0;
	if (com_randomFixes->integer) {
		if (randombytes(&randomseed, 4)) {
			// guess it failed. fall back to this.
			randomseed = time(NULL);
		}
	}
	else {
		randomseed = time(NULL);
	}
	srand(randomseed);
	Netchan_Init( rand() % 0xffff );	// pick a port value that should be nice and random

	VM_Init();
	SV_Init();

	com_dedicated->modified = qfalse;
	if ( !com_dedicated->integer ) {
		CL_Init();
	} else {
		CON_CreateConsoleWindow();
	}

	// set com_frameTime so that if a map is started on the
	// command line it will still be able to count on com_frameTime
	// being random enough for a serverid
	com_frameTime = Com_Milliseconds();

	// add + commands from command line
	Com_AddStartupCommands();

	// start in full screen ui mode
	Cvar_Set("r_uiFullScreen", "1");

	CL_StartHunkUsers();

	// make sure single player is off by default
	Cvar_Set("ui_singlePlayerActive", "0");

#ifdef MEM_DEBUG
	SH_Register();
#endif

	com_fullyInitialized = qtrue;
	Com_Printf ("--- Common Initialization Complete ---\n");
}




int CountByteDifferences(byte* a, byte*b, int length) {

	int sixtyfours = length / 8;
	int matches = 0;
	uint64_t* a64 = (uint64_t*)a;
	uint64_t* b64 = (uint64_t*)b;
	for (int i = 0; i < sixtyfours; i++, a64++, b64++) {
		if (*a64 == *b64) {
			matches += 8;
		}
		else {
			a = (byte*)a64;
			b = (byte*)b64;
			for (int j = 0; j < 8; j++,a++,b++) {
				matches += (*a == *b);
			}
		}
	}

	a = (byte*)a64;
	b = (byte*)b64;

	int remainder = length % 8;
	for (int i = 0; i < remainder; i++, a++, b++) {
		matches += (*a == *b);
	}

	return length - matches;
}





//==================================================================

void Com_WriteConfigToFile(const char *localfile, const char *globalfile) {
	fileHandle_t	fl = 0, fg = 0;

	fl = FS_FOpenFileWrite(localfile);
	if ( !fl ) {
		Com_Printf ("Couldn't write %s.\n", localfile);
		return;
	}

	if (globalfile != NULL) {
		fg = FS_FOpenBaseFileWrite(globalfile);
		if (!fg) {
			Com_Printf("Couldn't write %s.\n", globalfile);
			return;
		}
	}

	FS_Printf(fl, "// generated by jk2mv, do not modify\n");
	Key_WriteBindings(fl);
	Cvar_WriteVariables(fl, qtrue);
	if (globalfile == NULL) {
		FS_Printf(fl, "\n// global cvars\n");
		Cvar_WriteVariables(fl, qfalse);
	}
	FS_FCloseFile(fl);

	if (globalfile != NULL) {
		FS_Printf(fg, "// generated by jk2mv, do not modify\n");
		Cvar_WriteVariables(fg, qfalse);
		FS_FCloseFile(fg);
	}
}
void Com_WriteNonDefaultConfigToFile(const char *file, qboolean realtime) {
	fileHandle_t	fl = 0;

	fl = FS_FOpenFileWrite(file);
	if ( !fl ) {
		Com_Printf ("Couldn't write %s.\n", file);
		return;
	}

	FS_Printf(fl, "// generated by jk2mv, do not modify\n");
	Cvar_WriteNonDefaultVariables(fl, realtime);
	FS_FCloseFile(fl);

}


/*
===============
Com_WriteConfiguration

Writes key bindings and archived cvars to config file if modified
===============
*/
void Com_WriteConfiguration( void ) {
	// if we are quiting without fully initializing, make sure
	// we don't write out anything
	if ( !com_fullyInitialized ) {
		return;
	}

	if ( !(cvar_modifiedFlags & CVAR_ARCHIVE ) ) {
		return;
	}
	cvar_modifiedFlags &= ~CVAR_ARCHIVE;

#ifdef DEDICATED
	Com_WriteConfigToFile( "eternaljk2mvserver.cfg", NULL );
#else
	Com_WriteConfigToFile("eternaljk2mv.cfg", "eternaljk2mvglobal.cfg");
#endif
}


/*
===============
Com_WriteConfig_f

Write the config file to a specific name
===============
*/
void Com_WriteConfig_f( void ) {
	char	filename[MAX_QPATH];

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "Usage: writeconfig <filename>\n" );
		return;
	}

	Q_strncpyz( filename, Cmd_Argv(1), sizeof( filename ) );
	COM_SanitizeExtension( filename, sizeof( filename ), ".cfg" );
	Com_Printf( "Writing %s.\n", filename );
	Com_WriteConfigToFile(filename, NULL);
}
/*
===============
Com_WriteConfigDiff_f

Write the config file to a specific name
===============
*/
void Com_WriteConfigDiff_f( void ) {
	char	filename[MAX_QPATH];

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "Usage: writeconfigdiff <filename>\n" );
		return;
	}

	Q_strncpyz( filename, Cmd_Argv(1), sizeof( filename ) );
	COM_SanitizeExtension( filename, sizeof( filename ), ".cfg" );
	Com_Printf( "Writing diff to %s.\n", filename );
	Com_WriteNonDefaultConfigToFile(filename,qfalse);
}
/*
===============
Com_WriteConfigDiffRealtime_f

Write the config file to a specific name
===============
*/
void Com_WriteConfigDiffRealtime_f( void ) {
	char	filename[MAX_QPATH];

	if ( Cmd_Argc() != 2 ) {
		Com_Printf( "Usage: writeconfigdiff <filename>\n" );
		return;
	}

	Q_strncpyz( filename, Cmd_Argv(1), sizeof( filename ) );
	COM_SanitizeExtension( filename, sizeof( filename ), ".cfg" );
	Com_Printf( "Writing realtime diff to %s.\n", filename );
	Com_WriteNonDefaultConfigToFile(filename,qtrue);
}

/*
================
Com_ModifyMsec
================
*/
int Com_ModifyMsec( int msec ) {
	int		clampTime;

	//
	// modify time for debugging values
	//
	if ( com_fixedtime->integer ) {
		msec = com_fixedtime->integer;
	} else if ( com_timescale->value ) {
		msec *= com_timescale->value;
	} else if (com_cameraMode->integer) {
		msec *= com_timescale->value;
	}

	// don't let it scale below 1 msec
	if ( msec < 1 && com_timescale->value) {
		msec = 1;
	}

	if ( com_dedicated->integer ) {
		// dedicated servers don't want to clamp for a much longer
		// period, because it would mess up all the client's views
		// of time.
		if ( msec > 500 ) {
			if ( !svs.hibernation.enabled ) { // Hibernation mode causes this
				Com_Printf("Hitch warning: %i msec frame time\n", msec);
			}
		}
		clampTime = 5000;
	} else
	if ( !com_sv_running->integer ) {
		// clients of remote servers do not want to clamp time, because
		// it would skew their view of the server's time temporarily
		clampTime = 5000;
	} else {
		// for local single player gaming
		// we may want to clamp the time to prevent players from
		// flying off edges when something hitches.
		clampTime = 200;
	}

	if ( msec > clampTime ) {
		msec = clampTime;
	}

	if ( com_demoplaying && ( (cl_paused && cl_paused->integer) || !com_timescale->value)) {
		msec = 0;	// if we're playing demo and brought up menu via ESC or have timescale set to 0, pause demo
	}

	return msec;
}

/*
=================
Com_TimeVal
=================
*/
int Com_TimeVal(int minMsec) {
	int timeVal;

	timeVal = Sys_Milliseconds() - com_frameTime;

	if (timeVal >= minMsec)
		timeVal = 0;
	else
		timeVal = minMsec - timeVal;

	return timeVal;
}

/*
=================
Com_Frame
=================
*/
void Com_Frame( qboolean noDelay) {
	int		msec, minMsec;
	int		timeVal;
	static int	lastTime = 0, bias = 0;

	int timeBeforeFirstEvents = 0;
	int timeBeforeServer = 0;
	int timeBeforeEvents = 0;
	int timeBeforeClient = 0;
	int timeAfter = 0;

	if (setjmp(abortframe) > 0) {
		Com_CatchError();
		return;			// an ERR_DROP was thrown
	}

	// write config file if anything changed
	Com_WriteConfiguration();

	// Update DB connection details if they changed
	DB_CheckCvars();

	//
	// main event loop
	//
	if ( com_speeds->integer ) {
		timeBeforeFirstEvents = Sys_Milliseconds ();
	}

	// Figure out how much time we have
	if (!com_timedemo->integer) {
		if (com_dedicated->integer)
			minMsec = SV_FrameMsec();
		else {
			if (noDelay)
				minMsec = 0; // did i put this in the right place?
#if MONITORSTATUS_MAYBE_KNOWABLE
			else if (com_screensaverActive->integer && com_maxfpsScreenSaver->integer > 0) 
				minMsec = 1000 / com_maxfpsScreenSaver->integer;
#endif
			else if (com_minimized->integer && com_maxfpsMinimized->integer > 0)
				minMsec = 1000 / com_maxfpsMinimized->integer;
			else if (com_unfocused->integer && com_maxfpsUnfocused->integer > 0)
				minMsec = 1000 / com_maxfpsUnfocused->integer;
			else if (com_maxfps->integer > 0)
				minMsec = 1000 / com_maxfps->integer;
			else
				minMsec = 1;

#ifndef DEDICATED
			// limit FPS while downloading so slow systems still reach full-speed
			if (CL_DownloadRunning())
				minMsec = 1000 / 20;
#endif

			timeVal = com_frameTime - lastTime;
			bias += timeVal - minMsec;

			if (minMsec > 0 && bias > minMsec - 1) 
				bias = minMsec - 1; // if 0 isn't allowed, don't drop to 0, or our cls.realtime tracking goes crazy due to Com_ModifyMsec() pushing 0 to 1 (actual measured time <=> tracked time)
			else if (bias > minMsec)
				bias = minMsec;

			// Adjust minMsec if previous frame took too long to render so
			// that framerate is stable at the requested value.
			minMsec -= bias;
		}
	} else
		minMsec = 1;

	timeVal = Com_TimeVal(minMsec);
	do {
		// Busy sleep the last millisecond for better timeout precision
		if (com_busyWait->integer || timeVal < 1)
			NET_Sleep(0);
		else
			NET_Sleep(timeVal - 1);
	} while ((timeVal = Com_TimeVal(minMsec)) != 0);

	// make sure mouse and joystick are only called once a frame
	IN_Frame();

	lastTime = com_frameTime;
	com_frameTime = Com_EventLoop();

	msec = com_frameTime - lastTime;

	Cbuf_Execute();

	// mess with msec if needed
	com_frameMsec = msec;
	msec = Com_ModifyMsec( msec );

	NET_HTTP_ProcessEvents();

	FS_CheckQueuedRenamesAll(); // see if we can process any pending renames

	//
	// server side
	//
	if ( com_speeds->integer ) {
		timeBeforeServer = Sys_Milliseconds ();
	}

	SV_Frame( msec );

	// if "dedicated" has been modified, start up
	// or shut down the client system.
	// Do this after the server may have started,
	// but before the client tries to auto-connect
	if ( com_dedicated->modified ) {
		// get the latched value
		Cvar_Get( "dedicated", "0", 0 );
		com_dedicated->modified = qfalse;
		if ( !com_dedicated->integer ) {
			CON_DeleteConsoleWindow();
			CL_Init();
			CL_StartHunkUsers();	//fire up the UI!
		} else {
			CL_Shutdown();
			CON_CreateConsoleWindow();
		}
	}

	//
	// client system
	//
	if ( !com_dedicated->integer ) {
		//
		// run event loop a second time to get server to client packets
		// without a frame of latency
		//
		if ( com_speeds->integer ) {
			timeBeforeEvents = Sys_Milliseconds ();
		}
		Com_EventLoop();
		Cbuf_Execute ();


		//
		// client side
		//
		if ( com_speeds->integer ) {
			timeBeforeClient = Sys_Milliseconds ();
		}

		CL_Frame( msec );

		if ( com_speeds->integer ) {
			timeAfter = Sys_Milliseconds ();
		}
	} else {
		if ( com_speeds->integer ) {
			timeAfter = timeBeforeEvents = timeBeforeClient = Sys_Milliseconds();
		}
		Cmd_DecrementWaitPhysical();
	}

	//
	// report timing information
	//
	if ( com_speeds->integer ) {
		int			all, sv, ev, cl;

		all = timeAfter - timeBeforeServer;
		sv = timeBeforeEvents - timeBeforeServer;
		ev = (timeBeforeServer - timeBeforeFirstEvents) + (timeBeforeClient - timeBeforeEvents);
		cl = timeAfter - timeBeforeClient;
		sv -= time_game;
		cl -= time_frontend + time_backend;

		Com_Printf ("frame:%i all:%3i sv:%3i ev:%3i cl:%3i gm:%3i rf:%3i bk:%3i\n",
					 com_frameNumber, all, sv, ev, cl, time_game, time_frontend, time_backend );
	}

	//
	// trace optimization tracking
	//
	if ( com_showtrace->integer ) {

		extern	int c_traces, c_brush_traces, c_patch_traces;
		extern	int	c_pointcontents;

		Com_Printf ("%4i traces  (%ib %ip) %4i points\n", c_traces,
			c_brush_traces, c_patch_traces, c_pointcontents);
		c_traces = 0;
		c_brush_traces = 0;
		c_patch_traces = 0;
		c_pointcontents = 0;
	}

#ifdef _WIN32
	if ( com_affinity->modified )
 	{
 		com_affinity->modified = qfalse;
		Sys_SetProcessorAffinity();
	}

	if (com_priority->modified)
	{
		com_priority->modified = qfalse;
		Sys_SetProcessPriority();
	}
#endif

	com_frameNumber++;
}

/*
=================
Com_Shutdown
=================
*/
void MSG_shutdownHuffman();
void Com_Shutdown (void)
{
	CM_ClearMap();
	SP_Shutdown();
	SE_ShutDown();

	// write config file if anything changed
	Com_WriteConfiguration();

	if (logfile > 0) {
		FS_FCloseFile (logfile);
		logfile = 0;
		com_logfile->integer = 0;//don't open up the log file again!!
	}

	if ( com_journalFile ) {
		FS_FCloseFile( com_journalFile );
		com_journalFile = 0;
	}

	MSG_shutdownHuffman();
/*
	// Only used for testing changes to huffman frequency table when tuning.
	{
		extern float Huff_GetCR(void);
		char mess[256];
		sprintf(mess,"Eff. CR = %f\n",Huff_GetCR());
		OutputDebugString(mess);
	}
*/
}


//------------------------------------------------------------------------

/*
=====================
Q_acos

the msvc acos doesn't always return a value between -PI and PI:

int i;
i = 1065353246;
acos(*(float*) &i) == -1.#IND0

	This should go in q_math but it is too late to add new traps
	to game and ui
=====================
*/
float Q_acos(float c) {
	float angle;

	angle = acosf(c);

	if (angle > (float) M_PI) {
		return (float)M_PI;
	}
	if (angle < -(float) M_PI) {
		return (float)M_PI;
	}
	return angle;
}

// Analogue to Q_acos, not sure if this limitation is necessary here as well
float Q_asin(float c) {
	float angle;

	angle = asinf(c);

	if (angle > (float) M_PI) {
		return (float)M_PI;
	}
	if (angle < -(float) M_PI) {
		return (float)M_PI;
	}
	return angle;
}

// multiprotocol support
mvversion_t glbpro;

void MV_SetCurrentGameversion(mvversion_t version) {
	glbpro = version;

	if ( com_fullyInitialized )
	{ // Only do this if we're fully initialized
		if ( version == VERSION_UNDEF )	Cvar_Set("version", va("%s %s %s", Q3_VERSION, PLATFORM_STRING, __DATE__ ));
		else							Cvar_Set("version", va("JK2MP: v1.%02dmv %s %s", version, PLATFORM_STRING, __DATE__)); // Set the version to JK2MP for compatibility reasons
	}
}

mvversion_t MV_GetCurrentGameversion() {
	return glbpro;
}

mvprotocol_t MV_GetCurrentProtocol() {
	switch ( MV_GetCurrentGameversion() )
	{
		case VERSION_1_02:
		case VERSION_1_03:
			return PROTOCOL15;
		case VERSION_1_04:
			return PROTOCOL16;
		default:
			return PROTOCOL_UNDEF;
	}
}

// for auto-complete (copied from OpenJK)
/*
=============================================================================

CONSOLE LINE EDITING

==============================================================================
*/

static const char *completionString;
static char shortestMatch[MAX_TOKEN_CHARS];
static int	matchCount;
static qboolean perfectMatch;
// field we are working on, passed to Field_AutoComplete(&g_consoleCommand for instance)
static field_t *completionField;
static qboolean wasComplete;

#define S_COMPLETION_COLOR S_COLOR_JK2MV



/*
===============
FindMatches

===============
*/
static void FindMatches( const char *s, qboolean meme) {
	int		i;

	if (meme) { // meme cmds must be spelled exactly
		if (Q_stricmp(s, completionString)) {
			return;
		}
	}
	else {
		if (Q_stricmpn(s, completionString, (int)strlen(completionString))) {
			return;
		}
	}
	matchCount++;

	if (!Q_stricmp(s, completionString)) {
		perfectMatch = qtrue;
	}

	if ( matchCount == 1 ) {
		Q_strncpyz( shortestMatch, s, sizeof( shortestMatch ) );
		return;
	}

	// cut shortestMatch to the amount common with s
	for ( i = 0 ; s[i] ; i++ ) {
		if ( tolower(shortestMatch[i]) != tolower(s[i]) ) {
			shortestMatch[i] = 0;
			break;
		}
	}
	if (!s[i])
	{
		shortestMatch[i] = 0;
	}
}

#ifndef DEDICATED
/*
===============
FullSkinName

Write full skin name ("model/skin") to dst. model string must begin
with a model name, optionally followed by a '/'. skinName must be a
name of a skin, optionally followed by "model_" prefix

 ===============
*/
static void FullSkinName( char *dst, size_t dstSize, const char *model, const char *skinName ) {
	char	*skinSep;

	// copy model name to dst
	Q_strncpyz(dst, model, dstSize);

	if ((skinSep = strchr(dst, '/'))) {
		*skinSep = '\0';
	}

	Q_strcat(dst, dstSize, "/");

	// append skin name so it's "model/skin"
	if (!Q_stricmpn( skinName, "model_", strlen("model_"))) {
		skinName += strlen("model_");
	}

	Q_strcat(dst, dstSize, skinName);
}

/*
===============
FindSkinMatches

===============
*/
static void FindSkinMatches( const char *s, qboolean meme ) {
	int			i;
	char		arg[MAX_TOKEN_CHARS];

	FullSkinName(arg, sizeof(arg), completionString, s);

	if ( Q_stricmpn( arg, completionString, (int)strlen( completionString ) ) ) {
		return;
	}
	matchCount++;
	if ( matchCount == 1 ) {
		Q_strncpyz( shortestMatch, arg, sizeof( shortestMatch ) );
		return;
	}

	// cut shortestMatch to the amount common with s
	for ( i = 0 ; arg[i] ; i++ ) {
		if ( tolower(shortestMatch[i]) != tolower(arg[i]) ) {
			shortestMatch[i] = 0;
			break;
		}
	}
	if (!arg[i])
	{
		shortestMatch[i] = 0;
	}
}

/*
===============
PrintSkinMatches

===============
*/
static void PrintSkinMatches( const char *s, qboolean meme ) {
	char		arg[MAX_TOKEN_CHARS];

	FullSkinName(arg, sizeof(arg), shortestMatch, s);

	if ( !Q_stricmpn( arg, shortestMatch, (int)strlen( shortestMatch ) ) ) {
		Com_Printf_Ext(qtrue, S_COMPLETION_COLOR "Skin " S_COLOR_WHITE "%s\n", arg );
	}
}

/*
===============
PrintModelMatches

===============
*/
static void PrintModelMatches( const char *s, qboolean meme ) {
	if (!Q_stricmpn(s, shortestMatch, (int)strlen(shortestMatch))) {
		Com_Printf_Ext(qtrue, S_COMPLETION_COLOR "Model " S_COLOR_WHITE "%s\n", s);
	}
}
#endif // !DEDICATED

/*
===============
PrintMatches

===============
*/
static void PrintMatches( const char *s, qboolean meme ) {
	if (meme) {
		if (!Q_stricmp(s, shortestMatch)) {
			Com_Printf_Ext(qtrue, S_COMPLETION_COLOR "Cmd  " S_COLOR_WHITE "%s\n", s);
		}
	}
	else {
		if (!Q_stricmpn(s, shortestMatch, (int)strlen(shortestMatch))) {
			Com_Printf_Ext(qtrue, S_COMPLETION_COLOR "Cmd  " S_COLOR_WHITE "%s\n", s);
		}
	}
}

/*
===============
PrintArgMatches

===============
*/
#if 0
// This is here for if ever commands with other argument completion
static void PrintArgMatches( const char *s ) {
	if ( !Q_stricmpn( s, shortestMatch, strlen( shortestMatch ) ) ) {
		Com_Printf( S_COLOR_WHITE"  %s\n", s );
	}
}
#endif

#ifndef DEDICATED
/*
===============
PrintKeyMatches

===============
*/
static void PrintKeyMatches( const char *s, qboolean meme ) {
	if ( !Q_stricmpn( s, shortestMatch, (int)strlen( shortestMatch ) ) ) {
		Com_Printf_Ext(qtrue, S_COMPLETION_COLOR "Key  " S_COLOR_WHITE "%s\n", s );
	}
}
#endif

/*
===============
PrintFileMatches

===============
*/
static void PrintFileMatches( const char *s, qboolean meme ) {
	if (!Q_stricmpn(s, shortestMatch, (int)strlen(shortestMatch))) {
		Com_Printf_Ext(qtrue, S_COMPLETION_COLOR "File " S_COLOR_WHITE "%s\n", s);
	}
}

/*
===============
PrintCvarMatches

===============
*/
static void PrintCvarMatches( const char *s, qboolean meme) {
	char value[TRUNCATE_LENGTH] = {0};

	if ( !Q_stricmpn( s, shortestMatch, (int)strlen( shortestMatch ) ) ) {
		Com_TruncateLongString( value, Cvar_VariableString( s ) );
		Com_Printf_Ext(qtrue, S_COMPLETION_COLOR "Cvar " S_COLOR_WHITE "%s = " S_COMPLETION_COLOR "\"", s);
		Com_Printf_Ext(qfalse, S_COLOR_WHITE "%s", value);
		Com_Printf_Ext(qtrue, S_COMPLETION_COLOR "\"" S_COLOR_WHITE "\n");
	}
}


/*
==================
Field_CheckRep
==================
*/
void Field_CheckRep( field_t *edit ) {
#ifdef DEBUG
	int len = strlen(edit->buffer);

	assert( len < MAX_EDIT_LINE );
	assert( edit->widthInChars >= 0 );
	assert( edit->cursor >= 0 );
	assert( edit->cursor <= len );
	// scroll is adjusted when printing now
	// assert( edit->scroll >= 0 );
	// assert( edit->scroll <= len );

	assert( 0 <= edit->historyTail && edit->historyTail < FIELD_HISTORY_SIZE );
	assert( 0 <= edit->historyHead && edit->historyHead < FIELD_HISTORY_SIZE );
	assert( 0 <= edit->currentTail && edit->currentTail < FIELD_HISTORY_SIZE );

	if ( edit->historyHead <= edit->historyTail )
		assert( edit->historyHead <= edit->currentTail && edit->currentTail <= edit->historyTail );
	else
		assert( edit->currentTail <= edit->historyTail || edit->historyHead <= edit->currentTail );

	assert( edit->buffer == edit->bufferHistory[edit->currentTail] );
#endif // DEBUG
}

/*
==================
Field_Clear
==================
*/
void Field_Clear( field_t *edit ) {
	edit->buffer = edit->bufferHistory[0];
	Com_Memset( edit->buffer, 0, MAX_EDIT_LINE );
	edit->cursor = 0;
	edit->scroll = 0;
	edit->historyTail = 0;
	edit->historyHead = 0;
	edit->currentTail = 0;
	edit->typing = qfalse;
	edit->mod = qfalse;
}

/*
===============
Field_FindFirstSeparator
===============
*/
static char *Field_FindFirstSeparator( char *s ) {
	for ( size_t i=0; i<strlen( s ); i++ ) {
		if ( s[i] == ';' )
			return &s[ i ];
	}

	return NULL;
}

/*
===============
Field_Complete
===============
*/
static qboolean Field_Complete( void ) {
	int completionOffset;

	if ( matchCount == 0 )
	{
		wasComplete = qtrue;
		return qtrue;
	}

	completionOffset = (int)strlen(completionField->buffer) - (int)strlen(completionString);

	Q_strncpyz( &completionField->buffer[completionOffset], shortestMatch, MAX_EDIT_LINE - completionOffset );

	completionField->cursor = (int)strlen(completionField->buffer);

	if ( matchCount == 1 ) {
		Q_strcat( completionField->buffer, MAX_EDIT_LINE, " " );
		completionField->cursor++;
		wasComplete = qtrue;
		return qtrue;
	}

	if (!com_silentScreenshots->integer || Q_stricmp("screenshot", completionField->buffer)&&  Q_stricmp("screenshot_tga", completionField->buffer)) {
		Com_Printf("%c%s\n", CONSOLE_PROMPT_CHAR, completionField->buffer);
	}

	wasComplete = qfalse;
	return qfalse;
}

#ifndef DEDICATED
/*
===============
Field_CompleteKeyname
===============
*/
void Field_CompleteKeyname( void )
{
	matchCount = 0;
	perfectMatch = qfalse;
	shortestMatch[ 0 ] = 0;

	Key_KeynameCompletion( FindMatches );

	if( !Field_Complete( ) )
		Key_KeynameCompletion( PrintKeyMatches );
}

/*
===============
Field_CompleteModelName
===============
*/
void Field_CompleteModelname( void )
{
	const char *skinSep = strchr(completionString, '/');

	matchCount = 0;
	perfectMatch = qfalse;
	shortestMatch[ 0 ] = 0;

	if (!skinSep)
	{
		FS_FilenameCompletion( "models/players", "/", qtrue, FindMatches );

		if ( !Field_Complete() )
			FS_FilenameCompletion( "models/players", "/", qtrue, PrintModelMatches );
	}
	else
	{
		char	model[MAX_TOKEN_CHARS];
		char	path[MAX_QPATH];
		size_t	skinSepOffs = skinSep - completionString;

		Q_strncpyz(model, completionString, MIN(sizeof(model), skinSepOffs + 1));
		Com_sprintf(path, sizeof(path), "models/players/%s", model);

		FS_FilenameCompletion( path, ".skin", qtrue, FindSkinMatches );

		if ( !Field_Complete() )
			FS_FilenameCompletion( path, ".skin", qtrue, PrintSkinMatches );
	}
}
#endif

/*
===============
Field_CompleteFilename
===============
*/
void Field_CompleteFilename( const char *dir, const char *ext, qboolean stripExt, qboolean subFolders)
{
	matchCount = 0;
	perfectMatch = qfalse;
	shortestMatch[ 0 ] = 0;

	FS_FilenameCompletion( dir, ext, stripExt, FindMatches, subFolders);

	if ( !Field_Complete() )
		FS_FilenameCompletion( dir, ext, stripExt, PrintFileMatches, subFolders);
}

/*
===============
Field_CompleteCommand
===============
*/
void Field_CompleteCommand( char *cmd, qboolean doCommands, qboolean doCvars, qboolean doArguments, qboolean printWhenPerfectMatch)
{
	int completionArgument = 0;

	// Skip leading whitespace and quotes
	cmd += strspn( cmd, " \"" );

	Cmd_TokenizeStringIgnoreQuotes( cmd );
	completionArgument = Cmd_Argc();

	// If there is trailing whitespace on the cmd
	if ( *(cmd + strlen( cmd )-1) == ' ' ) {
		completionString = "";
		completionArgument++;
	}
	else
		completionString = Cmd_Argv( completionArgument - 1 );

	if ( completionArgument > 1 ) {
		const char *baseCmd = Cmd_Argv( 0 );
		char *p;

#ifndef DEDICATED
		if ( baseCmd[0] == '\\' || baseCmd[0] == '/' )
			baseCmd++;
#endif

		if( ( p = Field_FindFirstSeparator( cmd ) ) )
			Field_CompleteCommand( p + 1, qtrue, qtrue, doArguments, printWhenPerfectMatch); // Compound command
		else if ( doArguments )
			Cmd_CompleteArgument( baseCmd, cmd, completionArgument );
	}
	else {
		if ( completionString[0] == '\\' || completionString[0] == '/' )
			completionString++;

		matchCount = 0;
		perfectMatch = qfalse;
		shortestMatch[ 0 ] = 0;

		if ( strlen( completionString ) == 0 )
			return;

		if ( doCommands )
			Cmd_CommandCompletion( FindMatches );

		if ( doCvars )
			Cvar_CommandCompletion( FindMatches );

		if ( !Field_Complete() && (printWhenPerfectMatch || !perfectMatch) && (!com_silentScreenshots->integer || Q_stricmp(shortestMatch,"screenshot") && Q_stricmp(shortestMatch,"screenshot_tga"))) {
			// run through again, printing matches
			if ( doCommands )
				Cmd_CommandCompletion( PrintMatches );

			if ( doCvars )
				Cvar_CommandCompletion( PrintCvarMatches );
		}
	}
}

/*
===============
Field_AutoComplete

Perform Tab expansion
===============
*/
void Field_AutoComplete( field_t *field, qboolean printWhenPerfectMatch) {
	if ( !field || !field->buffer[0] )
		return;

	completionField = field;

	Field_CompleteCommand( completionField->buffer, qtrue, qtrue, qtrue, printWhenPerfectMatch );
}

/*
===============
Field_AutoComplete2

Perform Tab expansion
===============
*/
void Field_AutoComplete2( field_t *field, qboolean doCommands, qboolean doCvars, qboolean doArguments, qboolean printWhenPerfectMatch) {
	if ( !field || !field->buffer[0] )
		return;

	completionField = field;

	Field_CompleteCommand( completionField->buffer, doCommands, doCvars, doArguments, printWhenPerfectMatch );
}

int Field_GetLastMatchCount()
{
	return matchCount;
}

qboolean Field_WasComplete()
{
	return wasComplete;
}




void Help_AllocSplitText(const char** desc, const char** help, const char* combined)
{
	if (*desc != NULL || *help != NULL) {
		// break here for some debugging fun
		return;
	}

	const char* const newLine = strchr(combined, '\n');
	if (!newLine) {
		*desc = CopyString(combined);
		return;
	}

	const int srcLen = strlen(combined);
	const int descLen = newLine - combined;
	const int helpLen = srcLen - descLen - 1;
	*desc = (char*)S_Malloc(descLen + 1);
	*help = (char*)S_Malloc(helpLen + 1);
	memcpy((char*)*desc, combined, descLen);
	memcpy((char*)*help, combined + descLen + 1, helpLen);
	((char*)*desc)[descLen] = '\0';
	((char*)*help)[helpLen] = '\0';
}


void Com_TruncatePrintString(char* buffer, int size, int maxLength)
{
	if (Q_PrintStrlen(buffer,qtrue,qfalse) <= maxLength)
		return;

	int byteIndex = Q_PrintStroff(buffer, maxLength,qtrue,qfalse);
	if (byteIndex < 0 || byteIndex >= size)
		byteIndex = size - 1;

	buffer[byteIndex - 4] = '.';
	buffer[byteIndex - 3] = '.';
	buffer[byteIndex - 2] = '.';
	buffer[byteIndex - 1] = '\n';
	buffer[byteIndex - 0] = '\0';
}


static void Com_PrintModules(module_t firstModule, int moduleMask, printf_t print)
{
#define MODULE_ITEM(Enum, Desc) Desc, 
	static const char* ModuleNames[MODULE_MAX + 1] =
	{
		MODULE_LIST(MODULE_ITEM)
		""
	};
#undef MODULE_ITEM

	if (firstModule == MODULE_NONE || moduleMask == 0) {
		print("Module: Unknown\n");
		return;
	}

	const int otherModules = moduleMask & (~(1 << firstModule));

	if (otherModules)
		print("Modules: ");
	else
		print("Module: ");
	print("%s", ModuleNames[firstModule]);

	for (int i = 0; i < 32; ++i) {
		if ((otherModules >> i) & 1)
			print(", %s", ModuleNames[i]);
	}

	print("\n");
}

bool	Com_PrintfBoundsContain(printfBounds_t* bounds, int x, int y) {
	if (!bounds) {
		return false;
	}
	return x >= bounds->x && x < (bounds->x + bounds->w) && y >= bounds->y && y < (bounds->y + bounds->h);
}

printHelpResult_t Com_PrintHelp(const char* name, printf_t print, bool printNotFound, bool printModules, bool printFlags, int printSearch, int printWidth, int hoverX, int hoverY, cvarCallback_t cvarHovered, cmdCallback_t cmdHovered)
{
	qboolean isCvar = qfalse;
	const char* desc;
	const char* help;
	const char* registeredName;
	module_t firstModule;
	int moduleMask;
	if (Cvar_GetHelp(&desc, &help, name)) {
		isCvar = qtrue;
		Cvar_GetModuleInfo(&firstModule, &moduleMask, name);
		registeredName = Cvar_GetRegisteredName(name);
	}
	else if (Cmd_GetHelp(&desc, &help, name)) {
		Cmd_GetModuleInfo(&firstModule, &moduleMask, name);
		registeredName = Cmd_GetRegisteredName(name);
	}
	else {
		bool searchResults = false;
		if (printSearch) {
			int countCvars, countCmds,i;
			cvar_t* findBuf[20];
			cmd_function_t* findBufCmd[20];
			printfBounds_t* bounds;
			countCvars = Cvar_Search(name, findBuf, sizeof(findBuf)/sizeof(findBuf[0]));
			countCmds = Cmd_Search(name, findBufCmd, sizeof(findBuf)/sizeof(findBuf[0]));
			for (i = 0; i < countCvars; i++) {
				bounds = Cvar_PrintFirstHelpLine(findBuf[i]->name, print, printSearch > 1);
				if (cvarHovered && bounds && Com_PrintfBoundsContain(bounds, hoverX, hoverY)) {
					cvarHovered(findBuf[i], bounds);
				}
			}
			for (i = 0; i < countCmds; i++) {
				bounds = print(S_COLOR_CMD "%s\n", findBufCmd[i]->name);
				if (cmdHovered && bounds && Com_PrintfBoundsContain(bounds, hoverX, hoverY)) {
					cmdHovered(findBufCmd[i],bounds);
				}
			}
			searchResults = countCvars > 0 || countCmds > 0;
			if (searchResults) {
				return PHR_SEARCHRESULTS;
			}
		}
		if (printNotFound && !searchResults)
			print("found no cvar/command with the name '%s'\n", name);
		return PHR_NOTFOUND;
	}

	if (registeredName)
		name = registeredName;

	if (isCvar)
		Cvar_PrintFirstHelpLine(name, print, false);
	else
		print(S_COLOR_CMD "%s\n", name);

	const cvar_t* const cvar = Cvar_FindVar(name);
	if (cvar != NULL) {
		const char* const quote1 = cvar->type == CVART_STRING ? "\"" : "";
		const char* const quote2 = cvar->type == CVART_STRING ? "^7\"" : "^7";
		if (cvar->latchedString != NULL) {
			const char* combined =
				va("Current: %s" S_COLOR_VAL "%s%s (Latched: %s" S_COLOR_VAL "%s%s)\n",
					quote1, cvar->string, quote2, quote1, cvar->latchedString, quote2);
			if (Cvar_MustHide(cvar)) {
				combined = "(hidden)";
			}
			if (strlen(combined) < printWidth) {
				print(combined);
			}
			else {
				if (Cvar_MustHide(cvar)) {
					print("Current: %s" S_COLOR_VAL "(hidden)%s\n", quote1, quote2);
					print("Latched: %s" S_COLOR_VAL "(hidden)%s\n", quote1, quote2);
				} else{
					print("Current: %s" S_COLOR_VAL "%s%s\n", quote1, cvar->string, quote2);
					print("Latched: %s" S_COLOR_VAL "%s%s\n", quote1, cvar->latchedString, quote2);
				}
			}
		}
		else {
			if (Cvar_MustHide(cvar)) {
				print("Current: %s" S_COLOR_VAL "(hidden)" S_COLOR_HELP "%s\n", quote1, quote2);
			}
			else {
				print("Current: %s" S_COLOR_VAL "%s" S_COLOR_HELP "%s\n", quote1, cvar->string, quote2);
			}
		}
	}

	if (printModules)
		Com_PrintModules(firstModule, moduleMask, print);

	if (isCvar && printFlags)
		Cvar_PrintFlags(name, print);

	if (!desc) {
		if (printNotFound)
			print("no help text found for %s %s%s\n",
				isCvar ? "cvar" : "command", isCvar ? S_COLOR_CVAR : S_COLOR_CMD, name);
		return PHR_NOHELP;
	}

	const char firstLetter = toupper(*desc);
	print(S_COLOR_HELP "%c%s" S_COLOR_HELP ".\n", firstLetter, desc + 1);

	if (help)
		print(S_COLOR_HELP "%s\n", help);

	return PHR_HADHELP;
}



/*
====================
FloatAsInt
====================
*/
int FloatAsInt( float f )
{
	floatint_t fi;
	fi.f = f;
	return fi.i;
}

qboolean Com_GetLocalizedString(const char *reference, char *dst, size_t dstsize)
{
	qboolean result = qtrue;
	const char *string = "";
	const char *prefix = "";

	if (dstsize <= 0)
	{
		return qfalse;
	}

	string = SP_GetStringTextString(reference);

	if (string[0] == '\0')
	{
		string = SE_GetString(reference);
	}

	if (string[0] == '\0')
	{
		prefix = "??";
		string = reference;
		result = qfalse;
	}

	Com_sprintf(dst, dstsize, "%s%s", prefix, string);
	return result;
}

int Com_GetNumLanguages(void)
{
	return SP_LANGUAGE_MAX - 1;
}

void Com_GetLanguageName(int languageIndex, char *buffer, unsigned int bufferSize)
{
	const char *language = SP_GetLanguageStringFromNumber(languageIndex);
	Q_strncpyz(buffer, language, bufferSize);
}
