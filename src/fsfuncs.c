/*
  fsfuncs.c
  Filesystem functions source for iGame

  Copyright (c) 2018, Emmanuel Vasilakis

  This file is part of iGame.

  iGame is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  iGame is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with iGame. If not, see <http://www.gnu.org/licenses/>.
*/


/* MUI */
#include <libraries/mui.h>
#include <mui/NListview_mcc.h>

/* Prototypes */
#include <clib/alib_protos.h>
#include <proto/wb.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/muimaster.h>

#include <workbench/icon.h>

/* System */
#if defined(__amigaos4__)
#define ASL_PRE_V38_NAMES
#endif
#include <libraries/asl.h>

/* ANSI C */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

#define iGame_NUMBERS
#include "iGame_strings.h"

#include "iGameGUI.h"
#include "iGameExtern.h"
#include "strfuncs.h"
#include "slavesList.h"
#include "genresList.h"
#include "chipsetList.h"
#include "funcs.h"
#include "fsfuncs.h"

extern struct ObjApp* app;
extern char* executable_name;

/* structures */
struct FileRequester* request;

/* global variables */
extern char fname[255];
extern igame_settings *current_settings;

/*
 * Get the path of the parent folder
 */
void getParentPath(char *filename, char *result, int resultSize)
{
	BPTR fileLock = Lock(filename, SHARED_LOCK);
	if (fileLock)
	{
		BPTR folderLock = ParentDir(fileLock);
		NameFromLock(folderLock, result, resultSize);

		UnLock(folderLock);
		UnLock(fileLock);
	}
}

/*
 * Get the filename of a folder/file from a path
 */
void getNameFromPath(char *path, char *result, unsigned int resultSize)
{
	BPTR pathLock = Lock(path, SHARED_LOCK);
	if (pathLock) {

	#if defined(__amigaos4__)
		struct ExamineData *data = ExamineObjectTags(EX_LockInput, pathLock, TAG_END);
		strncpy(result, data->Name, resultSize);
	#else
		struct FileInfoBlock *FIblock = (struct FileInfoBlock *)AllocVec(sizeof(struct FileInfoBlock), MEMF_CLEAR);

		if (Examine(pathLock, FIblock))
		{
			strncpy(result, FIblock->fib_FileName, resultSize);
			FreeVec(FIblock);
		}
	#endif
		UnLock(pathLock);
	}
}

void getFullPath(const char *path, char *result)
{
	char *buf = malloc(sizeof(char) * MAX_PATH_SIZE);
	strcpy(buf, path);
	if (path[0] == '/')
	{
		sprintf(buf, "PROGDIR:%s", path);
	}

	BPTR pathLock = Lock(buf, SHARED_LOCK);
	if (pathLock)
	{
		NameFromLock(pathLock, result, sizeof(char) * MAX_PATH_SIZE);
		UnLock(pathLock);
		free(buf);
		return;
	}

	free(buf);
}

/*
 * Check if a path actually exists in hard disk.
 * - Return True if exists
 * - Return False if it doesn't exist
 */
BOOL check_path_exists(char *path)
{
	const BPTR lock = Lock(path, SHARED_LOCK);
	if (lock) {
		UnLock(lock);
		return TRUE;
	}

	return FALSE;
}

BOOL get_filename(const char *title, const char *positive_text, const BOOL save_mode)
{
	BOOL result = FALSE;
	if ((request = MUI_AllocAslRequest(ASL_FileRequest, NULL)) != NULL)
	{
		if (MUI_AslRequestTags(request,
						ASLFR_TitleText, title,
						ASLFR_PositiveText, positive_text,
						ASLFR_DoSaveMode, save_mode,
						ASLFR_InitialDrawer, PROGDIR,
						TAG_DONE))
		{
			memset(&fname[0], 0, sizeof fname);
			strcat(fname, request->fr_Drawer);
			if (fname[strlen(fname) - 1] != (UBYTE)58) /* Check for : */
				strcat(fname, "/");
			strcat(fname, request->fr_File);

			result = TRUE;
		}

		if (request)
			MUI_FreeAslRequest(request);
	}

	return result;
}

/* Copy a CSV field into dst, stripping surrounding quotes if present.
   Replicates substring(src,1,-2) inline: no heap allocation needed. */
static void parse_field(char *dst, const char *src, int dst_size)
{
	if (src[0] == '"')
	{
		int len = strlen(src);
		int max_copy = (len > 1) ? (len - 1) : 1;
		if (max_copy > dst_size)
			max_copy = dst_size;
		strlcpy(dst, src + 1, max_copy);
	}
	else
		strlcpy(dst, src, dst_size);
}

void slavesListLoadFromCSV(char *filename)
{
	FILE *fpgames = fopen(filename, "r");
	if (!fpgames)
		return;

	char *lineBuf = malloc(512);
	if (lineBuf == NULL)
	{
		msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
		fclose(fpgames);
		return;
	}

	char *buf;
	while (fgets(lineBuf, 512, fpgames) != NULL)
	{
		slavesList *node = malloc(sizeof(slavesList));
		if (node == NULL)
		{
			msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
			free(lineBuf);
			fclose(fpgames);
			return;
		}

		buf = strtok(lineBuf, ";");
		node->instance = atoi(buf);

		buf = strtok(NULL, ";");
		parse_field(node->title, buf, sizeof(node->title));

		buf = strtok(NULL, ";");
		parse_field(node->genre, buf, sizeof(node->genre));
		if (isStringEmpty(node->genre))
			strlcpy(node->genre, "Unknown", sizeof(node->genre));
		addGenreInList(node->genre);

		buf = strtok(NULL, ";");
		parse_field(node->path, buf, sizeof(node->path));

		buf = strtok(NULL, ";");
		node->favourite = atoi(buf);

		buf = strtok(NULL, ";");
		node->times_played = atoi(buf);

		buf = strtok(NULL, ";");
		node->last_played = atoi(buf);

		buf = strtok(NULL, ";");
		node->hidden = atoi(buf);

		buf = strtok(NULL, ";");
		node->deleted = atoi(buf);

		buf = strtok(NULL, ";");
		node->user_title[0] = '\0';
		if (buf)
			parse_field(node->user_title, buf, sizeof(node->user_title));

		buf = strtok(NULL, ";");
		node->year = 0;
		if (buf)
			node->year = atoi(buf);

		buf = strtok(NULL, ";");
		node->players = 0;
		if (buf)
			node->players = atoi(buf);

		buf = strtok(NULL, ";");
		node->chipset[0] = '\0';
		if (buf && buf[0] != '\n')
			parse_field(node->chipset, buf, sizeof(node->chipset));
		addChipsetInList(node->chipset);

		slavesListAddTail(node);
	}
	fclose(fpgames);
	free(lineBuf);
}

/* Write a decimal integer into buf without format-string parsing overhead */
static char *csv_append_int(char *p, int val)
{
	char tmp[12];
	int len = 0;
	if (val < 0) { *p++ = '-'; val = -val; }
	if (val == 0) { *p++ = '0'; return p; }
	while (val > 0) { tmp[len++] = '0' + (val % 10); val /= 10; }
	while (len > 0) *p++ = tmp[--len];
	return p;
}

/* Copy a string into buf without format-string parsing overhead */
static char *csv_append_str(char *p, const char *s)
{
	while (*s) *p++ = *s++;
	return p;
}

BOOL deleteFile(const char *path)
{
#ifdef __amigaos4__
	return Delete((CONST_STRPTR)path) ? TRUE : FALSE;
#else
	return DeleteFile((CONST_STRPTR)path) ? TRUE : FALSE;
#endif
}

/* Puts a file that was written completely in place of another, so a failed write never leaves half a file */
BOOL replaceFile(const char *tmpPath, const char *path)
{
	if (check_path_exists((char *)path) && !deleteFile(path))
		return FALSE;

	return Rename((CONST_STRPTR)tmpPath, (CONST_STRPTR)path) ? TRUE : FALSE;
}

/* The list is written to a temporary file first, so the previous one stays safe if the writing fails */
BOOL slavesListSaveToCSV(const char *filename)
{
	set(app->TX_Status, MUIA_Text_Contents, (const char*)GetMBString(MSG_SavingGamelist));

	char tmpFilename[MAX_PATH_SIZE];
	snprintf(tmpFilename, sizeof(tmpFilename), "%s.tmp", filename);

	FILE *fpgames = fopen(tmpFilename, "w");
	if (!fpgames)
	{
		msg_box((const char*)GetMBString(MSG_FailedOpeningGameslist));
		return FALSE;
	}

	/* Larger write buffer reduces AmigaDOS Write() calls (each is a message-passing round trip) */
	char *iobuf = malloc(4096);
	if (iobuf)
		setvbuf(fpgames, iobuf, _IOFBF, 4096);

	/* Line buffer sized for worst-case field lengths:
	   title(128) + user_title(128) + path(256) + genre(32) + chipset(16)
	   + 8 int fields (up to 11 digits each) + quotes/semicolons/newline */
	char line[700];
	slavesList *currPtr = getSlavesListHead();
	while (currPtr != NULL)
	{
		char *p = line;
		p = csv_append_int(p, currPtr->instance);                           *p++ = ';';
		*p++ = '"'; p = csv_append_str(p, currPtr->title);      *p++ = '"'; *p++ = ';';
		*p++ = '"'; p = csv_append_str(p, currPtr->genre);      *p++ = '"'; *p++ = ';';
		*p++ = '"'; p = csv_append_str(p, currPtr->path);       *p++ = '"'; *p++ = ';';
		p = csv_append_int(p, currPtr->favourite);                          *p++ = ';';
		p = csv_append_int(p, currPtr->times_played);                       *p++ = ';';
		p = csv_append_int(p, currPtr->last_played);                        *p++ = ';';
		p = csv_append_int(p, currPtr->hidden);                             *p++ = ';';
		p = csv_append_int(p, currPtr->deleted);                            *p++ = ';';
		*p++ = '"'; p = csv_append_str(p, currPtr->user_title); *p++ = '"'; *p++ = ';';
		p = csv_append_int(p, currPtr->year);                               *p++ = ';';
		p = csv_append_int(p, currPtr->players);                            *p++ = ';';
		*p++ = '"'; p = csv_append_str(p, currPtr->chipset);    *p++ = '"'; *p++ = ';';
		*p++ = '\n';
		fwrite(line, 1, p - line, fpgames);
		currPtr = currPtr->next;
	}

	BOOL saved = !ferror(fpgames);
	if (fclose(fpgames) != 0)
		saved = FALSE;
	free(iobuf);

	if (saved)
		saved = replaceFile(tmpFilename, filename);

	if (!saved)
	{
		deleteFile(tmpFilename);
		msg_box((const char*)GetMBString(MSG_ERR_SaveFile));
	}

	return saved;
}

/*
* Gets title from a slave file
* returns 0 on success, 1 on fail
*/
int get_title_from_slave(char* slave, char* title)
{
	char slave_title[MAX_SLAVE_TITLE_SIZE];

	struct slave_info
	{
		unsigned long security; // cppcheck-suppress unusedStructMember
		char id[8]; // cppcheck-suppress unusedStructMember
		unsigned short version;
		unsigned short flags; // cppcheck-suppress unusedStructMember
		unsigned long base_mem_size; // cppcheck-suppress unusedStructMember
		unsigned long exec_install; // cppcheck-suppress unusedStructMember
		unsigned short game_loader; // cppcheck-suppress unusedStructMember
		unsigned short current_dir; // cppcheck-suppress unusedStructMember
		unsigned short dont_cache; // cppcheck-suppress unusedStructMember
		char keydebug; // cppcheck-suppress unusedStructMember
		char keyexit; // cppcheck-suppress unusedStructMember
		unsigned long exp_mem; // cppcheck-suppress unusedStructMember
		unsigned short name;
		unsigned short copy; // cppcheck-suppress unusedStructMember
		unsigned short info; // cppcheck-suppress unusedStructMember
	};

	struct slave_info sl;

	FILE* fp = fopen(slave, "rbe");
	if (fp == NULL)
	{
		return 1;
	}

	//seek to +0x20
	fseek(fp, 32, SEEK_SET);
	fread(&sl, 1, sizeof sl, fp);

	//sl.Version = (sl.Version>>8) | (sl.Version<<8);
	//sl.name = (sl.name>>8) | (sl.name<<8);

	//printf ("[%s] [%d]\n", sl.ID, sl.Version);

	//sl.name holds the offset for the slave name
	fseek(fp, sl.name + 32, SEEK_SET);
	//title = calloc (1, 100);
	//fread (title, 1, 100, fp);

	if (sl.version < 10)
	{
		fclose(fp);
		return 1;
	}

	for (int i = 0; i <= 99; i++)
	{
		slave_title[i] = fgetc(fp);
		if (slave_title[i] == '\n')
		{
			slave_title[i] = '\0';
			break;
		}
	}

	strcpy(title, slave_title);
	fclose(fp);

	return 0;
}

/*
 * Set the item title name based on the path on disk
 */
void getTitleFromPath(char *path, char *result, int resultSize)
{
	int bufSize = sizeof(char) * MAX_PATH_SIZE;
	char *buf = AllocVec(bufSize, MEMF_CLEAR);
	char *itemFolderPath = AllocVec(bufSize, MEMF_CLEAR);

	getParentPath(path, itemFolderPath, bufSize);
	if (itemFolderPath)
	{
		getNameFromPath(itemFolderPath, buf, bufSize);

		if (current_settings->no_smart_spaces)
		{
			strncpy(result, buf, resultSize);
		}
		else
		{
			add_spaces_to_string(buf, result, resultSize);
		}
	}
	FreeVec(itemFolderPath);
	FreeVec(buf);
}

// Get the application's executable name
char *get_executable_name(int argc, char **argv)
{
	// argc is zero when run from the Workbench,
	// positive when run from the CLI
	if (argc == 0)
	{
		// in AmigaOS, argv is a pointer to the WBStartup message
		// when argc is zero (run under the Workbench)
		struct WBStartup* argmsg = (struct WBStartup *)argv;
		struct WBArg* wb_arg = argmsg->sm_ArgList; /* head of the arg list */

		executable_name = wb_arg->wa_Name;
	}
	else
	{
		// Run from the CLI
		executable_name = argv[0];
	}

	return executable_name;
}

// This reveals the item window on Workbench
void open_current_dir(void)
{
	int bufSize = sizeof(char) * MAX_PATH_SIZE;
	char *buf = AllocVec(bufSize, MEMF_CLEAR);
	char *game_title = NULL;

#if !defined(__morphos__)
	if (get_wb_version() < 44)
	{
		// workbench.library doesn't support OpenWorkbenchObjectA yet
		return;
	}
#endif

	// Get the selected item from the list
	DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, MUIV_NList_GetEntry_Active, &game_title);
	if (game_title == NULL || strlen(game_title) == 0)
	{
		msg_box((const char*)GetMBString(MSG_SelectGameFromList));
		return;
	}

	slavesList *existingNode = NULL;
	if ((existingNode = slavesListSearchByTitle(game_title, sizeof(char) * MAX_SLAVE_TITLE_SIZE)) == NULL)
	{
		msg_box((const char*)GetMBString(MSG_SelectGameFromList));
		return;
	}

	getParentPath(existingNode->path, buf, bufSize);
	if(!buf)
	{
		msg_box((const char*)GetMBString(MSG_DirectoryNotFound));
		return;
	}

	// Open path directory on workbench
#if defined(__morphos__)
	int execSize = sizeof(char) * MAX_EXEC_SIZE;
	char *exec = AllocVec(execSize, MEMF_CLEAR);
	snprintf(exec, execSize, "open %s", buf);
	Execute(exec, 0, 0);
	FreeVec(exec);
#else
	OpenWorkbenchObject(buf);
#endif
	FreeVec(buf);
}

// Check if the path is a folder or a partition
BOOL isPathFolder(char *path)
{
	if (path[strlen(path)-1] == ':')
		return FALSE;

	return TRUE;
}

/*
* Get the icon tooltypes and copies them in result
* The path needs to be the full file path without .info at the end
*/
void getIconTooltypes(char *path, char *result)
{
	if (IconBase)
	{
		struct DiskObject *diskObj = GetDiskObjectNew(path);
		if(diskObj)
		{
			if (diskObj->do_ToolTypes == NULL)
			{
				FreeDiskObject(diskObj);
				return;
			}
			char *buf = AllocVec(sizeof(char) * MAX_TOOLTYPE_SIZE, MEMF_CLEAR);

			// cppcheck-suppress redundantInitialization
			for (STRPTR *tool_types = diskObj->do_ToolTypes; (buf = *tool_types); ++tool_types)
			{
				if (!strncmp(buf, "*** DON'T EDIT", 14) || !strncmp(buf, "IM", 2))
					continue;

				strcat(result, buf);
				strcat(result, "\n");
			}
			FreeVec(buf);
			FreeDiskObject(diskObj);
		}
	}
}

void setIconTooltypes(char *path, char *tooltypes)
{
	if (IconBase && (IconBase->lib_Version >= 44))
	{
		struct DiskObject *diskObj = GetIconTags(path, TAG_DONE);
		if(diskObj)
		{
			int toolTypesCnt = 0;

			char *buf = AllocVec(sizeof(char) * MAX_TOOLTYPE_SIZE, MEMF_CLEAR);

			// Get the number of the new tooltypes
			char **table = my_split(tooltypes, "\n");
			BOOL isLastLineEmpty = FALSE;

			for (table; (buf = *table); ++table) // cppcheck-suppress redundantInitialization
			{
				toolTypesCnt++;
				isLastLineEmpty = FALSE;
				if (buf[0] == '\0')
				{
					isLastLineEmpty = TRUE;
				}
			}
			if (!isLastLineEmpty)
			{
				toolTypesCnt++;
			}

			unsigned char **newToolTypes = AllocVec(sizeof(char *) * toolTypesCnt, MEMF_CLEAR);
			if (newToolTypes)
			{
				char **table2 = my_split(tooltypes, "\n");
				int table2Cnt = 0;
				for (table2; (buf = *table2); ++table2) // cppcheck-suppress redundantInitialization
				{
					newToolTypes[table2Cnt] = buf;
					table2Cnt++;
				}

				newToolTypes[toolTypesCnt-1] = NULL;

				diskObj->do_ToolTypes = newToolTypes;

				LONG errorCode;
				BOOL success;
				success = PutIconTags(path, diskObj,
					ICONPUTA_DropNewIconToolTypes, TRUE,
					ICONA_ErrorCode, &errorCode,
				TAG_DONE);

				if(success == FALSE)
				{
					msg_box((const char*)GetMBString(MSG_ICONPICTURESTORE_FAILED));
				}

				FreeVec(newToolTypes);
			}

			FreeDiskObject(diskObj);
		}
	}
}

/*
* Check if the needed slave file is set in .info tooltypes
* The infoFile needs to be the full file path without .info at the end
*/
BOOL checkSlaveInTooltypes(char *infoFile, char *slaveName)
{
	struct DiskObject *diskObj = GetDiskObjectNew(infoFile);
	if(diskObj)
	{
		if (MatchToolValue(FindToolType(diskObj->do_ToolTypes, "SLAVE"), slaveName))
		{
			FreeDiskObject(diskObj);
			return TRUE;
		}
		FreeDiskObject(diskObj);
	}
	return FALSE;
}

/*
* Prepare the exec command based on icon tooltypes
* The infoFile needs to be the full file path without .info at the end
*/
void prepareWHDExecution(char *infoFile, char *result)
{
	char *tooltypes = AllocVec(sizeof(char) * 1024, MEMF_CLEAR);
	getIconTooltypes(infoFile, tooltypes);

	char *buf = AllocVec(sizeof(char) * MAX_TOOLTYPE_SIZE, MEMF_CLEAR);
	char **table = my_split(tooltypes, "\n");
	strcpy(result, "whdload");
	for (table; (buf = *table); ++table)  // cppcheck-suppress redundantInitialization
	{
		if (buf[0] == ' ') continue;
		if (buf[0] == '(') continue;
		if (buf[0] == '*') continue;
		if (buf[0] == ';') continue;
		if (buf[0] == '\0') continue;
		if (buf[0] == -69) continue; // »
		if (buf[0] == -85) continue; // «
		if (buf[0] == 34) continue; // \"
		if (buf[0] == '.') continue;
		if (buf[0] == '=') continue;
		if (buf[0] == '#') continue;
		if (buf[0] == '!') continue;

		char** tmpTbl = my_split(buf, "=");
		if (tmpTbl[1] != NULL)
		{
			if (tmpTbl[1][0] == '$')
			{
				sprintf(buf, "%s=%d", tmpTbl[0], hex2dec((char *)tmpTbl[1]));
			}
			else if (isNumeric(tmpTbl[1]))
			{
				sprintf(buf, "%s=%s", tmpTbl[0], tmpTbl[1]);
			}
			else
			{
				sprintf(buf, "%s=\"%s\"", tmpTbl[0], tmpTbl[1]);
			}
		}

		strcat(result, " ");
		strcat(result, buf);
	}

	FreeVec(buf);
	FreeVec(tooltypes);
}

void getIGameDataInfo(char *igameDataPath, slavesList *node)
{
	const BPTR fpigamedata = Open(igameDataPath, MODE_OLDFILE);
	if (fpigamedata)
	{
		int lineSize = 64;
		char *line = malloc(lineSize * sizeof(char));
		while (FGets(fpigamedata, line, lineSize))
		{
			char *key = strtok(line, "=");
			char *value = strtok(NULL, "\n");

			if (key && value && strlen(value) > 0)
			{
				if(current_settings->useIgameDataTitle && !strcmp(key, "title"))
				{
					strncpy(node->title, value, MAX_SLAVE_TITLE_SIZE);
				}

				if(!strcmp(key, "chipset"))
				{
					strncpy(node->chipset, value, MAX_CHIPSET_SIZE);
				}

				if(!strcmp(key, "genre"))
				{
					strncpy(node->genre, value, MAX_GENRE_NAME_SIZE);
				}

				if(!strcmp(key, "year") && isNumeric(value))
				{
					node->year=atoi(value);
				}

				if(!strcmp(key, "players") && isNumeric(value))
				{
					node->players=atoi(value);
				}

				if(!strcmp(key, "exe") && !isStringEmpty(value) && !strcasestr(value, ".slave"))
				{
					strncpy(node->path, value, MAX_PATH_SIZE);
				}
			}
		}

		free(line);
		Close(fpigamedata);
	}
}

void loadGenresFromFile(void)
{
	const BPTR fpgenres = Open(DEFAULT_GENRES_FILE, MODE_OLDFILE);
	if (fpgenres)
	{
		int lineSize = MAX_GENRE_NAME_SIZE;
		char *line = malloc(lineSize * sizeof(char));
		while (FGets(fpgenres, line, lineSize) != NULL)
		{
			line[strlen(line) - 1] = '\0';
			if (!isStringEmpty(line))
			{
				addGenreInList(line);
			}
		}

		free(line);
		Close(fpgenres);
	}
}

BOOL isPathOnAssign(const char *path)
{
	if ((path == NULL) || (path[0] == '/'))
		return FALSE;

	int bufSize = sizeof(char) * MAX_PATH_SIZE;
	char *volume = malloc(bufSize);
	for (int i = 0; i < strlen(path) - 1; i++) {
		if (path[i] != ':') {
			volume[i] = path[i];
		}
		else
		{
			volume[i] = ':';
			volume[i+1] = '\0';
			break;
		}
	}

	char *buf = malloc(bufSize);
	getFullPath(volume, buf);
	if (!strcmp(volume, buf))
	{
		free(volume);
		free(buf);
		return FALSE;
	}

	free(buf);
	free(volume);
	return TRUE;
}
