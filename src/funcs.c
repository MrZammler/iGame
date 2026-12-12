/*
  funcs.c
  Misc functions for iGame

  Copyright (c) 2019, Emmanuel Vasilakis and contributors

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
#include <mui/Guigfx_mcc.h>
#include <mui/TextEditor_mcc.h>
#include <mui/NListview_mcc.h>
#include <mui/Urltext_mcc.h>

/* Prototypes */
#include <clib/alib_protos.h>
#include <proto/lowlevel.h>
#include <proto/wb.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/icon.h>
#include <proto/graphics.h>
#include <proto/muimaster.h>

/* System */
#if defined(__amigaos4__)
#include <dos/obsolete.h>
#define ASL_PRE_V38_NAMES
#endif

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
#include "fsfuncs.h"
#include "slavesList.h"
#include "genresList.h"
#include "chipsetList.h"
#include "funcs.h"
#include "collections.h"

#ifdef BENCH
#define BENCH_DECLARE     struct DateStamp _bench_s, _bench_e
#define BENCH_START()     DateStamp(&_bench_s)
#define BENCH_END(lbl) \
    DateStamp(&_bench_e); \
    { LONG _t = (_bench_e.ds_Minute - _bench_s.ds_Minute) * 3000L \
              + (_bench_e.ds_Tick   - _bench_s.ds_Tick); \
      printf("[BENCH] " lbl ": %ld ticks (%ld ms)\n", _t, _t * 20L); }
#else
#define BENCH_DECLARE
#define BENCH_START()
#define BENCH_END(lbl)
#endif

extern struct ObjApp* app;
extern struct Library *IconBase;
extern char* executable_name;
extern BOOL blockGuiGfx;

/* global variables */
char fname[255];

/* function definitions */
static int get_cycle_index(Object *);
static int get_radio_index(Object *);
static void showSlavesList(void);
static LONG xget(Object *, ULONG);
static void setLastScanBitfield(void);
static void showDefaultScreenshot(void);
static void applyListColumns(void);

igame_settings *current_settings = NULL;
listFilters filters = {0};

/* The screenshot that is shown now */
static char prvScreenshot[MAX_PATH_SIZE];

/* The list has changes that are not saved in its CSV */
static BOOL listChanged = FALSE;

/* Set while the genres and chipsets are rebuilt. Their changes must not rebuild the main list, as the caller does it once */
static BOOL listRebuilding = FALSE;

#ifdef BENCH
static unsigned int listRebuildCount = 0; // How many times the main list is rebuilt, to find the extra ones
#endif

/* Columns of the main list, numbered like in its display hook. A bit for each column that is shown */
#define LIST_COLUMN_TITLE 0x01
#define LIST_COLUMN_YEAR 0x02
#define LIST_COLUMN_PLAYERS 0x04
#define LIST_COLUMNS 3

static const int listColumnWeight[LIST_COLUMNS] = {70, 15, 15};
static unsigned int listColumnsShown = 0; // Set when the list is made
static LONG listColumnWidth[LIST_COLUMNS] = {-1, -1, -1}; // Widths the user gave to the columns, -1 for the default
static char listFormat[64];

void setStatusText(char *text)
{
	set(app->TX_Status, MUIA_Text_Contents, text);
}

static void apply_settings()
{
	if (current_settings == NULL)
		return;

	set(app->CH_Screenshots, MUIA_Selected, current_settings->hide_screenshots);
	set(app->CH_NoGuiGfx, MUIA_Selected, current_settings->no_guigfx);

	if (current_settings->screenshot_width == 160 && current_settings->screenshot_height == 128)
	{
		set(app->CY_ScreenshotSize, MUIA_Cycle_Active, 0);
		set(app->STR_Width, MUIA_Disabled, TRUE);
		set(app->STR_Height, MUIA_Disabled, TRUE);
	}
	else if (current_settings->screenshot_width == 320 && current_settings->screenshot_height == 256)
	{
		set(app->CY_ScreenshotSize, MUIA_Cycle_Active, 1);
		set(app->STR_Width, MUIA_Disabled, TRUE);
		set(app->STR_Height, MUIA_Disabled, TRUE);
	}
	else
	{
		set(app->CY_ScreenshotSize, MUIA_Cycle_Active, 2);
		set(app->STR_Width, MUIA_Disabled, FALSE);
		set(app->STR_Height, MUIA_Disabled, FALSE);
		set(app->STR_Width, MUIA_String_Integer, current_settings->screenshot_width);
		set(app->STR_Height, MUIA_String_Integer, current_settings->screenshot_height);
	}

	set(app->RA_TitlesFrom, MUIA_Radio_Active, current_settings->titles_from_dirs);
	set(app->CH_SmartSpaces, MUIA_Selected, current_settings->no_smart_spaces);
	set(app->CH_SmartSpaces, MUIA_Disabled, !current_settings->titles_from_dirs);

	set(app->CH_UseIgameDataTitle, MUIA_Selected, current_settings->useIgameDataTitle);
	set(app->CH_ListYear, MUIA_Selected, current_settings->show_year_column);
	set(app->CH_ListPlayers, MUIA_Selected, current_settings->show_players_column);
	set(app->CH_SaveStatsOnExit, MUIA_Selected, current_settings->save_stats_on_exit);
	set(app->CH_FilterUseEnter, MUIA_Selected, current_settings->filter_use_enter);
	set(app->CH_HideSidepanel, MUIA_Selected, current_settings->hide_side_panel);
	set(app->CH_StartWithFavorites, MUIA_Selected, current_settings->start_with_favorites);
}

static void setDefaultSettings(igame_settings *settings)
{
	current_settings->no_guigfx				= TRUE;
	current_settings->filter_use_enter		= TRUE;
	current_settings->hide_side_panel		= FALSE;
	current_settings->save_stats_on_exit	= TRUE;
	current_settings->no_smart_spaces		= FALSE;
	current_settings->useIgameDataTitle		= TRUE;
	current_settings->titles_from_dirs		= TRUE;
	current_settings->hide_screenshots		= TRUE;
	current_settings->screenshot_width		= 160;
	current_settings->screenshot_height		= 128;
	current_settings->start_with_favorites	= FALSE;
	current_settings->lastScanSetup			= 0;
	current_settings->show_year_column		= TRUE;
	current_settings->show_players_column	= TRUE;
	current_settings->default_collection[0] = '\0';
}

static void getPrefsPath(STRPTR prefsPath, STRPTR prefsFile)
{
	strcpy(prefsPath, "ENVARC:");
	strncat(prefsPath, prefsFile, MAX_PATH_SIZE - 5);
	if (!check_path_exists(prefsPath))
	{
		strcpy(prefsPath, "PROGDIR:");
		strncat(prefsPath, prefsFile, MAX_PATH_SIZE - 10);
	}
}

igame_settings *load_settings(const char* filename)
{
	const int buffer_size = 512;

	STRPTR file_line = malloc(buffer_size * sizeof(char));
	if (file_line == NULL)
	{
		msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
		return NULL;
	}

	STRPTR prefsPath = AllocVec(sizeof(char) * MAX_PATH_SIZE, MEMF_CLEAR);
	if(prefsPath == NULL)
	{
		msg_box((const char*)GetMBString(MSG_NotEnoughMemory));

		free(file_line);
		return NULL;
	}
	getPrefsPath(prefsPath, (STRPTR)filename);

	if (current_settings != NULL)
	{
		free(current_settings);
		current_settings = NULL;
	}
	current_settings = (igame_settings *)calloc(1, sizeof(igame_settings));
	setDefaultSettings(current_settings);

	if (check_path_exists(prefsPath))
	{
		const BPTR fpsettings = Open(prefsPath, MODE_OLDFILE);
		if (fpsettings)
		{
			do
			{
				if (FGets(fpsettings, file_line, buffer_size) == NULL)
					break;

				file_line[strlen(file_line) - 1] = '\0';
				if (strlen(file_line) == 0)
					continue;

				if (!strncmp(file_line, "no_guigfx=", 10))
					current_settings->no_guigfx = atoi((const char*)file_line + 10);
				if (!strncmp(file_line, "filter_use_enter=", 17))
					current_settings->filter_use_enter = atoi((const char*)file_line + 17);
				if (!strncmp(file_line, "hide_side_panel=", 16))
					current_settings->hide_side_panel = atoi((const char*)file_line + 16);
				if (!strncmp(file_line, "save_stats_on_exit=", 19))
					current_settings->save_stats_on_exit = atoi((const char*)file_line + 19);
				if (!strncmp(file_line, "no_smart_spaces=", 16))
					current_settings->no_smart_spaces = atoi((const char*)file_line + 16);
				if (!strncmp(file_line, "titles_from_dirs=", 17))
					current_settings->titles_from_dirs = atoi((const char*)file_line + 17);
				if (!strncmp(file_line, "hide_screenshots=", 17))
					current_settings->hide_screenshots = atoi((const char*)file_line + 17);
				if (!strncmp(file_line, "screenshot_width=", 17))
					current_settings->screenshot_width = atoi((const char*)file_line + 17);
				if (!strncmp(file_line, "screenshot_height=", 18))
					current_settings->screenshot_height = atoi((const char*)file_line + 18);
				if (!strncmp(file_line, "start_with_favorites=", 21))
					current_settings->start_with_favorites = atoi((const char*)file_line + 21);
				if (!strncmp(file_line, "use_igame.data_title=", 21))
					current_settings->useIgameDataTitle = atoi((const char*)file_line + 21);
				if (!strncmp(file_line, "show_year_column=", 17))
					current_settings->show_year_column = atoi((const char*)file_line + 17);
				if (!strncmp(file_line, "show_players_column=", 20))
					current_settings->show_players_column = atoi((const char*)file_line + 20);
				if (!strncmp(file_line, "last_scan_setup=", 16))
					current_settings->lastScanSetup = atoi((const char*)file_line + 16);
				if (!strncmp(file_line, "default_collection=", 19))
					strncpy(current_settings->default_collection, (const char*)file_line + 19, MAX_COLLECTION_NAME_SIZE);
			}
			while (1);

			Close(fpsettings);
		}
	}

	if (current_settings->lastScanSetup == 0)
		setLastScanBitfield();

	if (prefsPath)
		FreeVec(prefsPath);

	if (file_line)
		free(file_line);

	return current_settings;
}

void populateGenresLists(void)
{
	nnset(app->LV_GenresList, MUIA_List_Quiet, TRUE);

	// Add Show All in genres list
	DoMethod(app->LV_GenresList, MUIM_List_InsertSingle, GetMBString(MSG_FilterShowAll), MUIV_List_Insert_Bottom);

	loadGenresFromFile();
	addGenreInList(GetMBString(MSG_UnknownGenre));
	sortGenresList();

	genresList *currPtr = getGenresListHead();

	// The cycle of the genres has room for a number of them and an end. The list shows all of them
	const int genresMax = (int)(sizeof(app->GenresContent) / sizeof(app->GenresContent[0])) - 1;
	int cnt = 0;
	while (currPtr != NULL)
	{
		DoMethod(app->LV_GenresList, MUIM_List_InsertSingle, currPtr->title, MUIV_List_Insert_Bottom);
		if (cnt < genresMax)
			app->GenresContent[cnt] = currPtr->title;

		DoMethod(app->LV_WI_Information_Genre, MUIM_List_InsertSingle, currPtr->title, MUIV_List_Insert_Bottom);

		cnt++;
		currPtr = currPtr->next;
	}

	genresListNodeCount(cnt);
	app->GenresContent[cnt < genresMax ? cnt : genresMax] = NULL;

	nnset(app->CY_AddGameGenre, MUIA_Cycle_Entries, app->GenresContent);
	nnset(app->LV_GenresList, MUIA_List_Active, MUIV_List_Active_Top);
	nnset(app->LV_GenresList, MUIA_List_Quiet, FALSE);
}

static void populateChipsetList(void)
{
	chipsetList *currPtr = getChipsetListHead();

	// The first entry is "Show all", and the ones after the limit can't be filtered
	int cnt = 1;
	app->CY_ChipsetListContent[cnt] = (unsigned char*)GetMBString(MSG_FilterShowAll);
	while (currPtr != NULL && cnt <= MAX_CHIPSETS)
	{
		app->CY_ChipsetListContent[cnt] = currPtr->title;
		cnt++;
		currPtr = currPtr->next;
	}

	app->CY_ChipsetListContent[cnt] = NULL;
	set(app->CY_ChipsetList, MUIA_Cycle_Entries, app->CY_ChipsetListContent);
}

static void loadActiveCollectionCSV(void)
{
	const collection *col = getActiveCollection();
	if (!col)
		return;

	char csv_path[MAX_PATH_SIZE];
	build_collection_csv_path(col, csv_path, sizeof(csv_path));

	BENCH_DECLARE;
	BENCH_START();
	slavesListLoadFromCSV(csv_path);
	BENCH_END("CSV load");
}

// Clears the list of items
static void clear_gameslist(void)
{
	DoMethod(app->LV_GamesList, MUIM_NList_Clear);
	set(app->LV_GamesList, MUIA_NList_Quiet, TRUE);
}

// Replaces the loaded lists with the ones of the active collection
void collection_reload_lists(void)
{
	emptySlavesList();
	emptyGenresList();
	emptyChipsetList();

	// Clearing the genres changes its selection, and that must not rebuild the main list now
	listRebuilding = TRUE;
	DoMethod(app->LV_GenresList, MUIM_List_Clear);
	listRebuilding = FALSE;
	DoMethod(app->LV_WI_Information_Genre, MUIM_List_Clear);

	// Reset the filters to show all
	nnset(app->STR_Filter, MUIA_String_Contents, "");
	nnset(app->CY_FilterList, MUIA_Cycle_Active, GROUP_SHOWALL);
	nnset(app->CY_ChipsetList, MUIA_Cycle_Active, 0);

	loadActiveCollectionCSV();

	populateGenresLists();
	populateChipsetList();
	filter_change();

	showDefaultScreenshot();
}

void app_start(void)
{
	/* Initialize collections registry from prefs file */
	initCollectionsRegistry();
	load_collections_prefs();

	/* Load default collection from igame.prefs if set */
	if (current_settings && !isStringEmpty(current_settings->default_collection))
	{
		collection *default_col = getCollectionsHead();
		while (default_col)
		{
			if (strcmp(default_col->name, current_settings->default_collection) == 0)
			{
				setActiveCollection(default_col);
				default_col->is_default = 1;  /* Sync UI checkbox state */
				break;
			}
			default_col = default_col->next;
		}
	}

	collection_update_window_title();
	collection_menu_rebuild();

	apply_settings();

	if (current_settings->start_with_favorites)
	{
		filters.showGroup = GROUP_FAVOURITES;
		nnset(app->CY_FilterList, MUIA_Cycle_Active, GROUP_FAVOURITES); // The list is filled later, with this filter
	}

	DoMethod(app->App,
		MUIM_Application_Load,
		MUIV_Application_Load_ENVARC
	);

	set(app->WI_MainWindow, MUIA_Window_Open, TRUE);

	// Load the default collection's list, if there is one
	setStatusText(GetMBString(MSG_LoadingSavedList));
	set(app->WI_MainWindow, MUIA_Window_Sleep, TRUE);
	loadActiveCollectionCSV();

	populateGenresLists();
	populateChipsetList();
	filter_change();
	set(app->WI_MainWindow, MUIA_Window_Sleep, FALSE);
	set(app->WI_MainWindow, MUIA_Window_ActiveObject, app->LV_GamesList);
}

// Reads the filters from the gadgets. It is false if the title is too short to filter
static BOOL readFilters(void)
{
	char *title = NULL;
	char *genreSelection = NULL;
	filters.showGenre[0] = '\0';
	filters.showGroup = get_cycle_index(app->CY_FilterList);
	filters.showChipset[0] = '\0';

	get(app->STR_Filter, MUIA_String_Contents, &title);
	if (!current_settings->filter_use_enter && strlen(title) > 0 && strlen(title) < MIN_TITLE_FILTER_CHARS) {
		return FALSE;
	}

	if (title && strlen(title) > 0)
	{
		string_to_lower(title);
		strncpy(filters.title, title, sizeof(filters.title));
	}
	else filters.title[0] = '\0';

	if (!current_settings->hide_side_panel)
	{
		DoMethod(app->LV_GenresList, MUIM_List_GetEntry,
			MUIV_List_GetEntry_Active, &genreSelection);

		if (genreSelection)
			strncpy(filters.showGenre, genreSelection, sizeof(filters.showGenre));

		if (!genreSelection || !strcmp(genreSelection, GetMBString(MSG_FilterShowAll)))
			filters.showGenre[0] = '\0';

		// Get selected chipset from the cycle box
		int chipsetIndex = get_cycle_index(app->CY_ChipsetList);
		strncpy(filters.showChipset, app->CY_ChipsetListContent[chipsetIndex], sizeof(filters.showChipset));
		if (chipsetIndex == 0)
			filters.showChipset[0] = '\0';
	}

	return TRUE;
}

void filter_change(void)
{
	if (listRebuilding)
	{
#ifdef BENCH
		printf("[BENCH] filter change skipped, the lists are being rebuilt\n");
#endif
		return;
	}

	if (readFilters())
		showSlavesList();
}

static BOOL createRunGameScript(slavesList *node)
{
	int bufSize = sizeof(char) * MAX_PATH_SIZE;
	char *buf = AllocVec(bufSize, MEMF_CLEAR);

	getParentPath(node->path, buf, bufSize);
	FILE* runGameScript = fopen("T:rungame", "we");
	if (!runGameScript)
	{
		printf("Could not open rungame file!");
		FreeVec(buf);
		return FALSE;
	}
	getParentPath(node->path, buf, bufSize);
	fprintf(runGameScript, "Cd \"%s\"\n", buf);
	getNameFromPath(node->path, buf, bufSize);
	fprintf(runGameScript, "Run >NIL: \"%s\"\n", buf);
	fclose(runGameScript);

	FreeVec(buf);
	return TRUE;
}

static void launchSlave(slavesList *node)
{
	int bufSize = sizeof(char) * MAX_PATH_SIZE;
	char *buf = AllocVec(bufSize, MEMF_CLEAR);

	getParentPath(node->path, buf, bufSize);
	const BPTR pathLock = Lock(buf, SHARED_LOCK);

	if (pathLock && IconBase)
	{
		struct FileInfoBlock *FIblock = (struct FileInfoBlock *)AllocVec(sizeof(struct FileInfoBlock), MEMF_CLEAR);

		const BPTR oldLock = CurrentDir(pathLock);

		if (Examine(pathLock, FIblock))
		{
			char *infoPath = AllocVec(bufSize, MEMF_CLEAR);
			while (ExNext(pathLock, FIblock))
			{
				if (
					(FIblock->fib_DirEntryType < 0) &&
					(strcasestr(FIblock->fib_FileName, ".info"))
				) {
					getFullPath(FIblock->fib_FileName, infoPath);
					cutEnd(infoPath, 5);

					// Get the slave filename
					getNameFromPath(node->path, buf, bufSize);
#if !defined(__morphos__)
					if (checkSlaveInTooltypes(infoPath, buf))
					{
#endif
						int execSize = sizeof(char) * MAX_EXEC_SIZE;
						char *exec = AllocVec(execSize, MEMF_CLEAR);

#if defined(__morphos__)
						snprintf(exec, execSize, "open %s", buf);
#else
						prepareWHDExecution(infoPath, exec);
#endif
						// Update statistics info
						node->last_played = 1;
						node->times_played++;
						listChanged = TRUE;

						// Save stats
						if (!current_settings->save_stats_on_exit)
							save_list();

						int success = Execute(exec, 0, 0);
						if (success == 0)
							msg_box((const char*)GetMBString(MSG_ErrorExecutingWhdload));

						FreeVec(exec);
						break;
#if !defined(__morphos__)
					}
#endif
				}
			}

			FreeVec(infoPath);
			FreeVec(FIblock);
		}

		UnLock(pathLock);
		CurrentDir(oldLock);
	}

	FreeVec(buf);
}

static void launchFromWB(slavesList *node)
{
	int bufSize = sizeof(char) * MAX_PATH_SIZE;
	char *buf = AllocVec(bufSize, MEMF_CLEAR);
	char *exec = AllocVec(bufSize, MEMF_CLEAR);

	strncpy(buf, "C:WBRun", bufSize);
	if (check_path_exists(buf))
	{
		sprintf(exec, "C:WBRun \"%s\"", node->path);
	}

	strncpy(buf, "C:WBLoad", bufSize);
	if (check_path_exists(buf))
	{
		sprintf(exec, "C:WBLoad \"%s\"", node->path);
	}

	if (isStringEmpty(exec))
	{
		if (createRunGameScript(node))
		{
			sprintf(exec, "Execute T:rungame");
		}
	}


	if (!isStringEmpty(exec))
	{
		// Update statistics info
		node->last_played = 1;
		node->times_played++;
		listChanged = TRUE;

		// Save stats
		if (!current_settings->save_stats_on_exit)
			save_list();

		int success = Execute(exec, 0, 0);
		if (success == 0)
			msg_box((const char*)GetMBString(MSG_ErrorExecutingWhdload));
	}

	FreeVec(exec);
	FreeVec(buf);
}

void launch_game(void)
{
	int bufSize = sizeof(char) * MAX_PATH_SIZE;
	char *buf = AllocVec(bufSize, MEMF_CLEAR);
	char *game_title = NULL;

	// Get the selected item from the list
	DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, MUIV_NList_GetEntry_Active, &game_title);
	if (game_title == NULL || game_title[0] == '\0')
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

	if(!check_path_exists(existingNode->path)) {
		msg_box((const char*)GetMBString(MSG_slavePathDoesntExist));
		return;
	}

	getNameFromPath(existingNode->path, buf, bufSize);

	// Slave file found
	if (strcasestr(buf, ".slave"))
	{
		launchSlave(existingNode);
	}
	else
	{
		launchFromWB(existingNode);
	}

	sprintf(buf, (const char *)GetMBString(MSG_TotalNumberOfGames), slavesListNodeCount(-1));
	setStatusText(buf);

	FreeVec(buf);
}

static void showSlavesList(void)
{
#ifdef BENCH
	printf("[BENCH] main list rebuild #%u\n", ++listRebuildCount);
#endif

	int cnt = 0;
	int bufSize = sizeof(char) * MAX_SLAVE_TITLE_SIZE;
	char *buf = malloc(bufSize);
	slavesList *currPtr = getSlavesListHead();
	int mostPlayedTimes = 0;

	clear_gameslist();

	while (currPtr != NULL)
	{
		if (
			(
				(!filters.showHiddenOnly && !currPtr->hidden) ||
				(filters.showHiddenOnly && currPtr->hidden)
			) && !currPtr->deleted
		) {
			// Filter the list by the selected genre
			if (
				!isStringEmpty(filters.showGenre) &&
				strncmp(filters.showGenre, currPtr->genre, sizeof(currPtr->genre))
			)
			{
				goto nextItem;
			}

			// Filter the list by the selected chipset
			if (
				!isStringEmpty(filters.showChipset) &&
				strncmp(filters.showChipset, currPtr->chipset, sizeof(currPtr->chipset))
			)
			{
				goto nextItem;
			}

			// Decide where the item name will be taken from
			if(!isStringEmpty(currPtr->user_title))
			{
				snprintf(buf, bufSize, "%s", currPtr->user_title);
			}
			else if(isStringEmpty(currPtr->user_title) && (currPtr->instance > 0))
			{
				snprintf(currPtr->user_title, sizeof(currPtr->user_title),
					"%s [%d]", currPtr->title, currPtr->instance);
				snprintf(buf, bufSize, "%s", currPtr->user_title);
			}
			else
			{
				snprintf(buf, bufSize, "%s", currPtr->title);
			}

			// Filter list based on entered string
			if (!isStringEmpty(filters.title) && !strcasestr(buf, filters.title))
			{
				goto nextItem;
			}

			// Filter results based on selected group
			if (filters.showGroup > 0) {
				switch (filters.showGroup)
				{
					case GROUP_FAVOURITES:
						if (!currPtr->favourite) goto nextItem;
						break;
					case GROUP_LAST_PLAYED:
						if (!currPtr->last_played) goto nextItem;
						break;
					case GROUP_MOST_PLAYED:
						if (currPtr->times_played > 0)
						{
							if (currPtr->times_played < mostPlayedTimes)
							{
								DoMethod(app->LV_GamesList,
									MUIM_NList_InsertSingle, currPtr,
									MUIV_NList_Insert_Bottom);
							}
							else
							{
								mostPlayedTimes = currPtr->times_played;

								DoMethod(app->LV_GamesList,
									MUIM_NList_InsertSingle, currPtr,
									MUIV_NList_Insert_Top);
							}
						}
						goto nextItem;
						break;
					case GROUP_NEVER_PLAYED:
						if (currPtr->times_played > 0)
						{
							goto nextItem;
						}
						break;
				}
			}

			DoMethod(app->LV_GamesList,
				MUIM_NList_InsertSingle, currPtr,
				MUIV_NList_Insert_Bottom);

			cnt++;
nextItem:
		}

		currPtr = currPtr->next;
	}
	DoMethod(app->LV_GamesList, MUIM_NList_Sort);
	set(app->LV_GamesList, MUIA_NList_Quiet, FALSE);

	sprintf(buf, (const char *)GetMBString(MSG_TotalNumberOfGames), slavesListNodeCount(cnt));
	setStatusText(buf);
	free(buf);
}

/*
 * Generate a title name based on user settings and the path
 */
static void generateItemName(char *path, char *result, int resultSize)
{
	if (current_settings->titles_from_dirs)
	{
		getTitleFromPath(path, result, resultSize);
	}
	else
	{
		get_title_from_slave(path, result);
		if (!strncmp(result, "", sizeof(char) * MAX_SLAVE_TITLE_SIZE))
		{
			getTitleFromPath(path, result, resultSize);
		}
	}
}

static int calcLastScanBitfield(void)
{
	int scanBitfield = 0;
	scanBitfield = 1 * current_settings->useIgameDataTitle;
	scanBitfield += 2 * current_settings->titles_from_dirs;
	if(current_settings->titles_from_dirs)
	{
		scanBitfield += 4 * current_settings->no_smart_spaces;
	}
	return scanBitfield;
}

static void setLastScanBitfield(void)
{
	current_settings->lastScanSetup = calcLastScanBitfield();
}

static BOOL examineFolder(char *path)
{
	BOOL success = TRUE;
	int bufSize = sizeof(char) * MAX_PATH_SIZE;
	char *buf = malloc(bufSize);
	if (buf == NULL)
	{
		msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
		return FALSE;
	}

	/* Cache results that are constant for this entire call */
	const BOOL pathIsFolder = isPathFolder(path);
	const int currentScanBitfield = calcLastScanBitfield();

	const BPTR lock = Lock(path, SHARED_LOCK);
	if (lock) {
		struct FileInfoBlock *FIblock = (struct FileInfoBlock *)AllocVec(sizeof(struct FileInfoBlock), MEMF_CLEAR);

		if (Examine(lock, FIblock))
		{
			while (ExNext(lock, FIblock))
			{
				if (FIblock->fib_DirEntryType > 0)
				{
					if (
						strncmp((unsigned char *)FIblock->fib_FileName, "data\0", 5) &&
						strncmp((unsigned char *)FIblock->fib_FileName, "Data\0", 5)
					) {
						strlcpy(buf, path, bufSize);
						if (pathIsFolder) strlcat(buf, "/", bufSize);
						strlcat(buf, FIblock->fib_FileName, bufSize);

						getFullPath(buf, buf);
						setStatusText(buf);
						if (!(success = examineFolder(buf))) break;
					}
				}

				if (FIblock->fib_DirEntryType < 0)
				{
					// igame.data found — build its path in buf (no extra allocation needed)
					if (current_settings->useIgameDataTitle && !strcmp(FIblock->fib_FileName, DEFAULT_IGAMEDATA_FILE))
					{
						slavesList *node = malloc(sizeof(slavesList));
						if (node == NULL)
						{
							msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
							FreeVec(FIblock);
							UnLock(lock);
							free(buf);
							return FALSE;
						}

						strlcpy(buf, path, bufSize);
						if (pathIsFolder) strlcat(buf, "/", bufSize);
						strlcat(buf, DEFAULT_IGAMEDATA_FILE, bufSize);

						memset(node, 0, sizeof(slavesList));
						node->exists = 1;

						getIGameDataInfo(buf, node);

						// Resolve relative path from igame.data into absolute node->path
						strncpy(buf, node->path, bufSize);
						strlcpy(node->path, path, sizeof(node->path));
						if (pathIsFolder) strlcat(node->path, "/", sizeof(node->path));
						strlcat(node->path, buf, sizeof(node->path));

						// Skip if relative path was empty, slave missing, or already listed
						if (
							isStringEmpty(buf) || !check_path_exists(node->path) ||
							(slavesListSearchByPath(node->path, sizeof(char) * MAX_PATH_SIZE) != NULL)
						) {
							free(node);
						}
						else
						{
							slavesListAddTail(node);
							addGenreInList(node->genre);
							addChipsetInList(node->chipset);
						}
					}

					// Slave file found
					if (strcasestr(FIblock->fib_FileName, ".slave"))
					{
						slavesList *existingNode = NULL;

						strlcpy(buf, path, bufSize);
						if (pathIsFolder) strlcat(buf, "/", bufSize);
						strlcat(buf, FIblock->fib_FileName, bufSize);

						// Find if already exists in the list and ignore it
						if (!(existingNode = slavesListSearchByPath(buf, bufSize)))
						{
							slavesList *node = malloc(sizeof(slavesList));
							if (node == NULL)
							{
								msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
								FreeVec(FIblock);
								UnLock(lock);
								free(buf);
								return FALSE;
							}

							memset(node, 0, sizeof(slavesList));
							node->exists = 1;
							strlcpy(node->genre, "Unknown", sizeof(node->genre));

							getFullPath(buf, buf);
							strlcpy(node->path, buf, sizeof(node->path));

							// if igame.data is enabled in settings use it;
							// reuse buf for its path (node->path already saved above)
							if (current_settings->useIgameDataTitle)
							{
								strlcpy(buf, path, bufSize);
								strlcat(buf, "/", bufSize);
								strlcat(buf, DEFAULT_IGAMEDATA_FILE, bufSize);
								if (check_path_exists(buf))
									getIGameDataInfo(buf, node);
							}

							// TODO: IDEA - Instead of adding at the tail insert it in sorted position
							if (isStringEmpty(node->title))
								generateItemName(node->path, node->title, sizeof(node->title));

							slavesListCountInstancesByTitle(node);
							slavesListAddTail(node);
							addGenreInList(node->genre);
							addChipsetInList(node->chipset);
						}
						else
						{
							if (current_settings->useIgameDataTitle)
							{
								// Build igame.data path in buf; getParentPath writes parent,
								// then we append the filename — no separate allocation needed
								getParentPath(existingNode->path, buf, bufSize);
								strlcat(buf, "/", bufSize);
								strlcat(buf, DEFAULT_IGAMEDATA_FILE, bufSize);
								if (check_path_exists(buf))
								{
									slavesList *node = malloc(sizeof(slavesList));
									if (node == NULL)
									{
										msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
										FreeVec(FIblock);
										UnLock(lock);
										free(buf);
										return FALSE;
									}

									memset(node, 0, sizeof(slavesList));
									node->exists = 1;
									strlcpy(node->genre, "Unknown", sizeof(node->genre));

									getIGameDataInfo(buf, node);

									strlcpy(existingNode->title, node->title, MAX_SLAVE_TITLE_SIZE);
									if (isStringEmpty(existingNode->title))
										generateItemName(existingNode->path, existingNode->title, sizeof(existingNode->title));

									if (!isStringEmpty(node->genre))
									{
										strlcpy(existingNode->genre, node->genre, MAX_GENRE_NAME_SIZE);
										addGenreInList(node->genre);
									}
									if (!isStringEmpty(node->chipset))
									{
										strlcpy(existingNode->chipset, node->chipset, MAX_CHIPSET_SIZE);
										addChipsetInList(node->chipset);
									}
									free(node);
								}
							}

							// If scan settings changed and igame.data is not used, regenerate title
							if (!current_settings->useIgameDataTitle && current_settings->lastScanSetup != currentScanBitfield)
								generateItemName(existingNode->path, existingNode->title, sizeof(existingNode->title));
						}
					}
				}
			}
			FreeVec(FIblock);
		}

		UnLock(lock);
	}

	free(buf);
	return success;
}

void scan_collection(void)
{
	const collection *col = getActiveCollection();
	if (col && col->scan_paths)
	{
		BENCH_DECLARE;
		BENCH_START();
		set(app->WI_MainWindow, MUIA_Window_Sleep, TRUE);

		char status[128];
		snprintf(status, sizeof(status), (const char*)GetMBString(MSG_ScanningPleaseWait), col->name);
		setStatusText(status);

		for (repos_list *path = col->scan_paths; path != NULL; path = path->next)
		{
			if(check_path_exists(path->repo))
			{
				if (!(examineFolder(path->repo))) break;
			}
		}
		setStatusText(GetMBString(MSG_ScanCompletedUpdatingList));
		save_list();

		// Genres and chipsets are made again first, so the main list is rebuilt once, with them
		listRebuilding = TRUE;
		DoMethod(app->LV_GenresList, MUIM_List_Clear);
		DoMethod(app->LV_WI_Information_Genre, MUIM_List_Clear);
		populateGenresLists();

		nnset(app->CY_ChipsetList, MUIA_Cycle_Active, 0);
		populateChipsetList();
		listRebuilding = FALSE;

		readFilters();
		showSlavesList();
		setLastScanBitfield();
		set(app->WI_MainWindow, MUIA_Window_Sleep, FALSE);
		BENCH_END("Folder scan");
	}
}

// Makes the format string of the main list for the columns, keeping their order
static void makeListFormat(unsigned int columns)
{
	listFormat[0] = '\0';

	for (int col = 0; col < LIST_COLUMNS; col++)
	{
		if (columns & (1 << col))
		{
			char entry[24];
			snprintf(entry, sizeof(entry), "%sBAR COL=%d W=%d", listFormat[0] ? "," : "", col, listColumnWeight[col]);
			strlcat(listFormat, entry, sizeof(listFormat));
		}
	}

}

// Sets the columns of the main list. The list is left locked, so nothing is redrawn while it changes
static void setListFormat(unsigned int columns)
{
	makeListFormat(columns);

	set(app->LV_GamesList, MUIA_NList_Quiet, TRUE);

	// The widths are calculated again with a new format, so the ones the user gave are set again
	set(app->LV_GamesList, MUIA_NList_Format, listFormat);

	for (int col = 0; col < LIST_COLUMNS; col++)
	{
		if ((columns & (1 << col)) && listColumnWidth[col] > 0)
			DoMethod(app->LV_GamesList, MUIM_NList_ColWidth, col, listColumnWidth[col]);
	}
}

// Keeps the widths that the user gave to the columns that are shown
static void rememberListWidths(void)
{
	for (int col = 0; col < LIST_COLUMNS; col++)
	{
		if (listColumnsShown & (1 << col))
		{
			const LONG width = DoMethod(app->LV_GamesList, MUIM_NList_ColWidth, col, MUIV_NList_ColWidth_Get);
			listColumnWidth[col] = width > 0 ? width : -1;
		}
	}
}

// The format for the list when it is made, with the columns the settings say.
// The widths saved in ENVARC: are the ones of the columns that were shown when iGame closed
const char *listInitialFormat(void)
{
	listColumnsShown = LIST_COLUMN_TITLE |
		(current_settings->show_year_column ? LIST_COLUMN_YEAR : 0) |
		(current_settings->show_players_column ? LIST_COLUMN_PLAYERS : 0);

	makeListFormat(listColumnsShown);
	return listFormat;
}

// Shows or hides the Year and Players columns of the main list, as the settings say
static void applyListColumns(void)
{
	const unsigned int columns = LIST_COLUMN_TITLE |
		(current_settings->show_year_column ? LIST_COLUMN_YEAR : 0) |
		(current_settings->show_players_column ? LIST_COLUMN_PLAYERS : 0);

	if (columns == listColumnsShown)
		return;

	rememberListWidths();

	// A list sorted by a column that goes away is sorted by title again
	const ULONG sortType = xget(app->LV_GamesList, MUIA_NList_SortType);
	const BOOL resort = sortType != MUIV_NList_SortType_None &&
		!(columns & (1 << (sortType & MUIV_NList_TitleMark_ColMask)));
	if (resort)
		set(app->LV_GamesList, MUIA_NList_SortType, MUIV_NList_SortType_None);

	setListFormat(columns);
	listColumnsShown = columns;

	if (resort)
		showSlavesList();

	// The list is drawn once, with all the changes
	set(app->LV_GamesList, MUIA_NList_Quiet, FALSE);
}

// Shows or hides the side panel and its screenshot, as the settings say, redrawing the window once
static void applyMainWindowLayout(BOOL panelShown, BOOL shotShown, BOOL noGuiGfx, int width, int height)
{
	const BOOL wantPanel = !current_settings->hide_side_panel;
	const BOOL wantShot = !current_settings->hide_screenshots;
	const BOOL panelChange = wantPanel != panelShown;
	const BOOL shotChange = wantShot != shotShown ||
		(wantShot && (current_settings->no_guigfx != noGuiGfx ||
			current_settings->screenshot_width != width ||
			current_settings->screenshot_height != height));

	if (!panelChange && !shotChange)
		return;

	// The filters of a hidden side panel can't be seen, so they are dropped
	BOOL filtersReset = FALSE;
	if (panelChange && !wantPanel && (filters.showGenre[0] != '\0' || filters.showChipset[0] != '\0'))
	{
		nnset(app->LV_GenresList, MUIA_List_Active, MUIV_List_Active_Top);
		nnset(app->CY_ChipsetList, MUIA_Cycle_Active, 0);
		filtersReset = TRUE;
	}

	DoMethod(app->GR_main, MUIM_Group_InitChange);

	if (shotChange)
	{
		// Only a side panel that is in the window needs to be told about the changes
		if (panelShown)
			DoMethod(app->GR_sidepanel, MUIM_Group_InitChange);

		DoMethod(app->GR_sidepanel, OM_REMMEMBER, app->Space_Sidepanel);
		DoMethod(app->GR_sidepanel, OM_REMMEMBER, app->CY_ChipsetList);
		DoMethod(app->GR_sidepanel, OM_REMMEMBER, app->LV_GenresList);

		if (app->GR_spacedScreenshot)
		{
			DoMethod(app->GR_sidepanel, OM_REMMEMBER, app->GR_spacedScreenshot);
			MUI_DisposeObject(app->GR_spacedScreenshot);
			app->GR_spacedScreenshot = NULL;
			app->IM_GameImage_0 = NULL;
			app->IM_GameImage_1 = NULL;
		}

		if (wantShot)
		{
			createScreenshotGroup(app);
			DoMethod(app->GR_sidepanel, OM_ADDMEMBER, app->GR_spacedScreenshot);
		}

		DoMethod(app->GR_sidepanel, OM_ADDMEMBER, app->Space_Sidepanel);
		DoMethod(app->GR_sidepanel, OM_ADDMEMBER, app->CY_ChipsetList);
		DoMethod(app->GR_sidepanel, OM_ADDMEMBER, app->LV_GenresList);

		if (panelShown)
			DoMethod(app->GR_sidepanel, MUIM_Group_ExitChange);

		// The new group shows the default image
		prvScreenshot[0] = '\0';
	}

	if (panelChange)
	{
		if (wantPanel)
		{
			DoMethod(app->GR_main, OM_ADDMEMBER, app->BL_Balance);
			DoMethod(app->GR_main, OM_ADDMEMBER, app->GR_sidepanel);
		}
		else
		{
			DoMethod(app->GR_main, OM_REMMEMBER, app->GR_sidepanel);
			DoMethod(app->GR_main, OM_REMMEMBER, app->BL_Balance);
		}
	}

	DoMethod(app->GR_main, MUIM_Group_ExitChange);

	if (filtersReset)
		filter_change();

	// Show the screenshot of the selected game again
	if (shotChange && wantShot)
		game_click();
}

static void replaceScreenshot(void)
{
	struct List *childsList = (struct List *)xget(app->GR_spacedScreenshot, MUIA_Group_ChildList);
	Object *cstate = (Object *)childsList->lh_Head;
	Object *child;

	DoMethod(app->GR_spacedScreenshot, MUIM_Group_InitChange);
	while ((child = (Object *)NextObject(&cstate)))
	{
		DoMethod(app->GR_spacedScreenshot, OM_REMMEMBER, child);
		MUI_DisposeObject(child);
	}
	DoMethod(app->GR_spacedScreenshot, OM_ADDMEMBER, HSpace(0));
	DoMethod(app->GR_spacedScreenshot, OM_ADDMEMBER, app->IM_GameImage_0 = app->IM_GameImage_1);
	DoMethod(app->GR_spacedScreenshot, OM_ADDMEMBER, HSpace(0));
	DoMethod(app->GR_spacedScreenshot, MUIM_Group_ExitChange);
}

static void show_screenshot(STRPTR screenshot_path)
{
	if (strcmp(screenshot_path, prvScreenshot))
	{
		app->IM_GameImage_1 = makeScreenshotImage(screenshot_path);

		if (app->IM_GameImage_1)
		{
			replaceScreenshot();
		}

		strcpy(prvScreenshot, screenshot_path);
	}
}

static void get_screenshot_path(char *game_title, char *result)
{
	int bufSize = sizeof(char) * MAX_PATH_SIZE;
	char *buf = malloc(bufSize);
	if(buf == NULL)
	{
		msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
		return;
	}

	slavesList *existingNode = NULL;
	if (existingNode = slavesListSearchByTitle(game_title, sizeof(char) * MAX_SLAVE_TITLE_SIZE))
	{
		getParentPath(existingNode->path, buf, bufSize);

		// Return the igame.iff from the game folder, if exists
		snprintf(result, sizeof(char) * MAX_PATH_SIZE, "%s/igame.iff", buf);
		if(checkImageDatatype(result))
		{
			free(buf);
			return;
		}

		// Return the slave icon from the game folder, if exists
		// TODO: Check if this item is a slave. If not don't use the substring
#if !defined(__morphos__)
		strlcpy(result, existingNode->path, sizeof(char) * MAX_PATH_SIZE);
		cutEnd(result, 6);
		strlcat(result, ".info", sizeof(char) * MAX_PATH_SIZE);
		if(checkImageDatatype(result))
		{
			free(buf);
			return;
		}
#endif

		// Return the default image from iGame folder, if exists
		if(check_path_exists(DEFAULT_SCREENSHOT_FILE))
		{
			snprintf(result, sizeof(char) * MAX_PATH_SIZE, "%s", DEFAULT_SCREENSHOT_FILE);
		}
	}
	free(buf);
}

static void showDefaultScreenshot(void)
{
	if (current_settings->hide_side_panel || current_settings->hide_screenshots)
		return;

	show_screenshot(DEFAULT_SCREENSHOT_FILE);
}

void game_click(void)
{
	if (current_settings->hide_side_panel || current_settings->hide_screenshots)
		return;

	char *game_title = NULL;
	DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, MUIV_NList_GetEntry_Active, &game_title);

	if (game_title) //for some reason, game_click is called and game_title is null??
	{
		char *image_path = AllocVec(sizeof(char) * MAX_PATH_SIZE, MEMF_CLEAR);
		if(image_path == NULL)
		{
			msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
			return;
		}

		get_screenshot_path(game_title, image_path);
		show_screenshot(image_path);

		FreeVec(image_path);
	}
}

// Shows the Properties window populating the information fields
void slaveProperties(void)
{
	char *title = NULL;
	DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, MUIV_NList_GetEntry_Active, &title);
	if(isStringEmpty(title))
	{
		msg_box((const char*)GetMBString(MSG_SelectGameFromList));
		return;
	}

	slavesList *node = NULL;
	if (node = slavesListSearchByTitle(title, sizeof(char) * MAX_SLAVE_TITLE_SIZE))
	{
		setSlavesListBuffer(node);

		set(app->TX_PropertiesGameTitle, MUIA_Text_Contents, node->title);
		if(!isStringEmpty(node->user_title))
		{
			set(app->TX_PropertiesGameTitle, MUIA_Text_Contents, node->user_title);
		}
		set(app->PA_PropertiesSlavePath, MUIA_String_Contents, node->path);

		updateToolTypesText(node->path);

		set(app->WI_Properties, MUIA_Window_Open, TRUE);
	}
}

// Save item properties when the user clicks on Save button
void saveItemProperties(void)
{
	char iconPath[MAX_PATH_SIZE];
	char *slavePath = NULL;
	ULONG tooltypesEnabled = 0;
	slavesList *node = getSlavesListBuffer();

	get(app->PA_PropertiesSlavePath, MUIA_String_Contents, &slavePath);
	strlcpy(node->path, slavePath, sizeof(node->path));
	listChanged = TRUE;

	get(app->TX_PropertiesTooltypes, MUIA_Disabled, &tooltypesEnabled);
	if (IconBase && (IconBase->lib_Version >= 44) && (tooltypesEnabled == 0))
	{
		// Save the tooltypes
		showDefaultScreenshot();
		STRPTR tooltypesBuffer = (STRPTR)DoMethod(app->TX_PropertiesTooltypes, MUIM_TextEditor_ExportText);
		strlcpy(iconPath, node->path, sizeof(iconPath));
		cutEnd(iconPath, 6);
		setIconTooltypes(iconPath, tooltypesBuffer);
		game_click();
	}
}

void updateToolTypesText(const char *buf)
{
	int pathSize = sizeof(char) * MAX_PATH_SIZE;
	char *pathBuffer = calloc(1, pathSize);
	char *tooltypesBuffer = calloc(1, sizeof(char) * 1024);
	if (pathBuffer == NULL || tooltypesBuffer == NULL)
	{
		msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
		return;
	}

	strlcpy(pathBuffer, buf, pathSize);
	if (strcasestr(buf, ".slave"))
	{
		cutEnd(pathBuffer, 6); // Remove the .slave extension
		getIconTooltypes(pathBuffer, tooltypesBuffer);
		set(app->TX_PropertiesTooltypes, MUIA_Disabled, FALSE);
		set(app->TX_PropertiesTooltypes, MUIA_TextEditor_Contents, tooltypesBuffer);
	}
	else
	{
		set(app->TX_PropertiesTooltypes, MUIA_TextEditor_Contents, "");
		set(app->TX_PropertiesTooltypes, MUIA_Disabled, TRUE);
	}
	free(pathBuffer);
	free(tooltypesBuffer);
}

void list_show_hidden(void)
{
	if (!filters.showHiddenOnly)
	{
		set(app->LV_GenresList, MUIA_Disabled, TRUE);
		filters.showHiddenOnly = TRUE;
	}
	else
	{
		set(app->LV_GenresList, MUIA_Disabled, FALSE);
		filters.showHiddenOnly = FALSE;
	}
	showSlavesList();
}

void app_stop(void)
{
	save_list_if_changed();

	memset(&fname[0], 0, sizeof fname);
	emptySlavesList();
	emptyGenresList();
	emptyChipsetList();
	cleanupCollectionsRegistry();

	if (current_settings)
	{
		free(current_settings);
		current_settings = NULL;
	}
}

void save_list(void)
{
	const collection *col = getActiveCollection();
	if (!col)
		return;

	char csv_path[MAX_PATH_SIZE];
	build_collection_csv_path(col, csv_path, sizeof(csv_path));

	BENCH_DECLARE;
	BENCH_START();
	if (slavesListSaveToCSV(csv_path))
		listChanged = FALSE;
	BENCH_END("CSV save");
}

// Saves the list only if it has changes. It is used when the list goes away, to not write it for nothing
void save_list_if_changed(void)
{
	if (listChanged)
		save_list();
}

// TODO: Make this work
void save_list_as(void)
{
	// TODO: Check if file exists, warn the user about overwriting it
	// if (get_filename("Save List As...", "Save", TRUE))
	// 	save_to_csv(fname, 0);
}

// TODO: Make this work
void open_list(void)
{
	if (get_filename("Open List", "Open", FALSE))
	{
		clear_gameslist();
		// load_games_list(fname);
	}
}

//function to return the dec eq of a hex no.
int hex2dec(char *hexin)
{
	unsigned int dec;
	//lose the first $ character
	hexin++;
	sscanf(hexin, "%x", &dec);
	return dec;
}

static LONG xget(Object* obj, ULONG attribute)
{
	LONG x;
	get(obj, attribute, &x);
	return x;
}

static int get_cycle_index(Object* obj)
{
	int index = 0;
	get(obj, MUIA_Cycle_Active, &index);
	return index;
}

static int get_radio_index(Object* obj)
{
	int index = 0;
	get(obj, MUIA_Radio_Active, &index);
	return index;
}

void setting_titles_from_changed(void)
{
	// Index=0 -> Titles from Slaves
	// Index=1 -> Titles from Dirs
	// Smart spaces only matter for the titles from the directories
	set(app->CH_SmartSpaces, MUIA_Disabled, get_radio_index(app->RA_TitlesFrom) != 1);
}

void setting_screenshot_size_changed(void)
{
	// Index=0 -> 160x128
	// Index=1 -> 320x256
	// Index=2 -> Custom size
	const BOOL custom = get_cycle_index(app->CY_ScreenshotSize) == 2;

	set(app->STR_Width, MUIA_Disabled, !custom);
	set(app->STR_Height, MUIA_Disabled, !custom);
}

// Takes the values of the settings window, applies them to the main window and closes the window
void settings_use(void)
{
	if (current_settings == NULL)
		return;

	// What the main window shows now
	const BOOL panelShown = !current_settings->hide_side_panel;
	const BOOL shotShown = !current_settings->hide_screenshots;
	const BOOL noGuiGfx = current_settings->no_guigfx;
	const int width = current_settings->screenshot_width;
	const int height = current_settings->screenshot_height;

	current_settings->filter_use_enter = (BOOL)xget(app->CH_FilterUseEnter, MUIA_Selected);
	current_settings->save_stats_on_exit = (BOOL)xget(app->CH_SaveStatsOnExit, MUIA_Selected);
	current_settings->no_smart_spaces = (BOOL)xget(app->CH_SmartSpaces, MUIA_Selected);
	current_settings->titles_from_dirs = get_radio_index(app->RA_TitlesFrom);
	current_settings->useIgameDataTitle = (BOOL)xget(app->CH_UseIgameDataTitle, MUIA_Selected);
	current_settings->hide_screenshots = (BOOL)xget(app->CH_Screenshots, MUIA_Selected);
	current_settings->hide_side_panel = (BOOL)xget(app->CH_HideSidepanel, MUIA_Selected);
	current_settings->show_year_column = (BOOL)xget(app->CH_ListYear, MUIA_Selected);
	current_settings->show_players_column = (BOOL)xget(app->CH_ListPlayers, MUIA_Selected);
	current_settings->start_with_favorites = (BOOL)xget(app->CH_StartWithFavorites, MUIA_Selected);

	// Without the GuiGfx libraries it can't be turned on
	current_settings->no_guigfx = blockGuiGfx ? TRUE : (BOOL)xget(app->CH_NoGuiGfx, MUIA_Selected);

	// Index=0 -> 160x128, Index=1 -> 320x256, Index=2 -> Custom size
	const int sizeIndex = get_cycle_index(app->CY_ScreenshotSize);
	if (sizeIndex == 0)
	{
		current_settings->screenshot_width = 160;
		current_settings->screenshot_height = 128;
	}
	else if (sizeIndex == 1)
	{
		current_settings->screenshot_width = 320;
		current_settings->screenshot_height = 256;
	}
	else
	{
		char *customWidth = NULL;
		char *customHeight = NULL;

		get(app->STR_Width, MUIA_String_Contents, &customWidth);
		get(app->STR_Height, MUIA_String_Contents, &customHeight);

		current_settings->screenshot_width = atoi(customWidth);
		current_settings->screenshot_height = atoi(customHeight);
	}

	applyMainWindowLayout(panelShown, shotShown, noGuiGfx, width, height);
	applyListColumns();

	set(app->WI_Settings, MUIA_Window_Open, FALSE);
}

// Opens the settings window, showing the settings that are applied now
void settings_window_open(void)
{
	// If it is already open, the user might be in the middle of changes
	if (!xget(app->WI_Settings, MUIA_Window_Open))
		apply_settings();

	set(app->WI_Settings, MUIA_Window_Open, TRUE);
}

void settings_save(void)
{
	settings_use();
	settings_write();
}

/*
 * Changes one value in the prefs file, or adds it at the end, and leaves everything else as it is.
 * It is for values that must be saved without saving the rest of the settings, which can have
 * changes that were only used and not saved.
 */
BOOL settings_write_value(const char *key, const char *value)
{
	const int lineSize = 512;
	BOOL saved = FALSE;
	STRPTR line = AllocVec(lineSize, MEMF_CLEAR);
	STRPTR path = AllocVec(MAX_PATH_SIZE, MEMF_CLEAR);
	STRPTR tmpPath = AllocVec(MAX_PATH_SIZE, MEMF_CLEAR);

	if (line && path && tmpPath)
	{
		getPrefsPath(path, (STRPTR)DEFAULT_SETTINGS_FILE);
		snprintf(tmpPath, MAX_PATH_SIZE, "%s.tmp", path);

		const BPTR out = Open(tmpPath, MODE_NEWFILE);
		if (out)
		{
			const size_t keyLength = strlen(key);
			BOOL found = FALSE;
			BOOL failed = FALSE;

			const BPTR in = check_path_exists(path) ? Open(path, MODE_OLDFILE) : 0;
			if (in)
			{
				while (FGets(in, line, lineSize))
				{
					size_t length = strlen(line);
					while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r'))
						line[--length] = '\0';

					if (!strncmp(line, key, keyLength) && line[keyLength] == '=')
					{
						// A repeated key is dropped, so the value is only once in the file
						if (found)
							continue;

						found = TRUE;
						snprintf(line, lineSize, "%s=%s", key, value);
					}

					if (FPuts(out, line) != 0 || FPutC(out, '\n') < 0)
						failed = TRUE;
				}
				Close(in);
			}

			if (!found)
			{
				snprintf(line, lineSize, "%s=%s\n", key, value);
				if (FPuts(out, line) != 0)
					failed = TRUE;
			}

			if (!Close(out))
				failed = TRUE;

			saved = !failed && replaceFile(tmpPath, path);
			if (!saved)
				deleteFile(tmpPath);
		}
	}

	if (line)
		FreeVec(line);
	if (path)
		FreeVec(path);
	if (tmpPath)
		FreeVec(tmpPath);

	return saved;
}

// Writes the settings as they are in memory, without reading them from the GUI
void settings_write(void)
{
	const int buffer_size = 512;
	char* file_line = malloc(buffer_size * sizeof(char));
	if (file_line == NULL)
	{
		msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
		return;
	}

	STRPTR prefsPath = AllocVec(sizeof(char) * MAX_PATH_SIZE, MEMF_CLEAR);
	if(prefsPath == NULL)
	{
		msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
		free(file_line);
		return;
	}
	getPrefsPath(prefsPath, (STRPTR)DEFAULT_SETTINGS_FILE);

	const BPTR fpsettings = Open(prefsPath, MODE_NEWFILE);
	if (!fpsettings)
	{
		msg_box((const char*)"Could not save Settings file!");
		FreeVec(prefsPath);
		free(file_line);
		return;
	}

	snprintf(file_line, buffer_size, "no_guigfx=%d\n", current_settings->no_guigfx);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "filter_use_enter=%d\n", current_settings->filter_use_enter);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "hide_side_panel=%d\n", current_settings->hide_side_panel);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "start_with_favorites=%d\n", current_settings->start_with_favorites);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "save_stats_on_exit=%d\n", current_settings->save_stats_on_exit);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "no_smart_spaces=%d\n", current_settings->no_smart_spaces);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "titles_from_dirs=%d\n", current_settings->titles_from_dirs);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "hide_screenshots=%d\n", current_settings->hide_screenshots);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "screenshot_width=%d\n", current_settings->screenshot_width);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "screenshot_height=%d\n", current_settings->screenshot_height);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "use_igame.data_title=%d\n", current_settings->useIgameDataTitle);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "show_year_column=%d\n", current_settings->show_year_column);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "show_players_column=%d\n", current_settings->show_players_column);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "last_scan_setup=%d\n", current_settings->lastScanSetup);
	FPuts(fpsettings, (CONST_STRPTR)file_line);
	snprintf(file_line, buffer_size, "default_collection=%s\n", current_settings->default_collection);
	FPuts(fpsettings, (CONST_STRPTR)file_line);

	Close(fpsettings);

	if (prefsPath)
		FreeVec(prefsPath);

	if (file_line)
		free(file_line);
}

void msg_box(const char* msg)
{
	struct EasyStruct msgbox;

	msgbox.es_StructSize = sizeof msgbox;
	msgbox.es_Flags = 0;
	msgbox.es_Title = (UBYTE*)GetMBString(MSG_WI_MainWindow);
	msgbox.es_TextFormat = (unsigned char*)msg;
	msgbox.es_GadgetFormat = (UBYTE*)GetMBString(MSG_BT_AboutOK);

	EasyRequest(NULL, &msgbox, NULL);
}

void add_non_whdload(void)
{
	set(app->STR_AddTitle, MUIA_String_Contents, NULL);
	set(app->PA_AddGame, MUIA_String_Contents, NULL);
	set(app->WI_AddNonWHDLoad, MUIA_Window_Open, TRUE);
}

void non_whdload_ok(void)
{
	int genreId = 0;
	char *path, *title;
	ULONG newpos;
	slavesList *node = malloc(sizeof(slavesList));

	node->instance = 0;
	node->title[0] = '\0';
	node->user_title[0] = '\0';
	node->genre[0] = '\0';
	node->arguments[0] = '\0';
	node->chipset[0] = '\0';
	node->times_played = 0;
	node->favourite = 0;
	node->last_played = 0;
	node->exists = 1;
	node->hidden = 0;
	node->deleted = 0;
	node->year = 0;
	node->players = 0;
	node->path[0] = '\0';

	get(app->PA_AddGame, MUIA_String_Contents, &path);
	getFullPath(path, node->path);

	get(app->STR_AddTitle, MUIA_String_Contents, &title);
	strncpy(node->title, title, sizeof(node->title));

	get(app->CY_AddGameGenre, MUIA_Cycle_Active, &genreId);
	strncpy(node->genre, app->GenresContent[genreId], sizeof(node->genre));

	if (isStringEmpty(title))
	{
		msg_box((const char*)GetMBString(MSG_NoTitleSpecified));
		free(node);
		return;
	}
	if (isStringEmpty(path))
	{
		msg_box((const char*)GetMBString(MSG_NoExecutableSpecified));
		free(node);
		return;
	}

	slavesListAddTail(node);
	listChanged = TRUE;

	set(app->LV_GamesList, MUIA_NList_Quiet, TRUE);
	DoMethod(app->LV_GamesList,
		MUIM_NList_InsertSingle, node,
		MUIV_NList_Insert_Bottom);
	get(app->LV_GamesList, MUIA_NList_InsertPosition, &newpos);
	set(app->LV_GamesList, MUIA_NList_Active, newpos);
	DoMethod(app->LV_GamesList, MUIM_NList_Sort);
	set(app->LV_GamesList, MUIA_NList_Quiet, FALSE);
}

static void joy_left(void)
{
  char *curr_game = NULL, *prev_game = NULL, *last_game = NULL;
  int ind;

  DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, MUIV_NList_GetEntry_Active, &curr_game);
  get(app->LV_GamesList, MUIA_NList_Active, &ind);

  if (curr_game == NULL || strlen(curr_game) == 0)
    {
      set(app->LV_GamesList, MUIA_NList_Active, MUIV_NList_Active_Top);
      return;
    }

  DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, ind--, &prev_game);
  if (prev_game == NULL)
	return;

  while (toupper(curr_game[0]) == toupper(prev_game[0]))
    {
      DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, ind--, &prev_game);
      if (prev_game == NULL)
	return;
    }

  last_game = prev_game;

  while (toupper(last_game[0]) == toupper(prev_game[0]))
    {
      DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, ind--, &prev_game);
      if (prev_game == NULL)
	return;
    }

  set(app->LV_GamesList, MUIA_NList_Active, ind+2);
}

static void joy_right(void)
{
  char *curr_game = NULL, *next_game = NULL;
  int ind;

  DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, MUIV_NList_GetEntry_Active, &curr_game);
  get(app->LV_GamesList, MUIA_NList_Active, &ind);

  if (curr_game == NULL || strlen(curr_game) == 0)
    {
      set(app->LV_GamesList, MUIA_NList_Active, MUIV_NList_Active_Top);
      return;
    }

  DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, ind++, &next_game);
  if (next_game == NULL)
	return;

  while (toupper(curr_game[0]) == toupper(next_game[0]))
    {
      DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, ind++, &next_game);
      if (next_game == NULL)
	return;
    }

  set(app->LV_GamesList, MUIA_NList_Active, ind-1);

}

ULONG get_wb_version(void)
{
	static ULONG ver = 0UL;

	if (ver != 0UL)
	{
		return ver;
	}

	if (WorkbenchBase == NULL)
	{
		//Really Workbench library should be already opened
		// Somehow we're running without Workbench.
		// Nothing to do since the version variable inits with 0.
		return ver;
	}

	// Save workbench.library version for later calls
	ver = WorkbenchBase->lib_Version;

	return ver;
}


static void joystick_buttons(ULONG val)
{
	//if (val & JPF_BUTTON_PLAY) printf("[PLAY/MMB]\n");
	//if (val & JPF_BUTTON_REVERSE) printf("[REVERSE]\n");
	//if (val & JPF_BUTTON_FORWARD) printf("[FORWARD]\n");
	//if (val & JPF_BUTTON_GREEN) printf("[SHUFFLE]\n");
	if (val & JPF_BUTTON_RED)
	{
		launch_game();
	}
	//if (val & JPF_BUTTON_BLUE) printf("[STOP/RMB]\n");
}

static void joystick_directions(ULONG val)
{
	if (val & JPF_JOY_UP)
		set(app->LV_GamesList, MUIA_NList_Active, MUIV_NList_Active_Up);

	if (val & JPF_JOY_DOWN)
		set(app->LV_GamesList, MUIA_NList_Active, MUIV_NList_Active_Down);

	if (val & JPF_JOY_LEFT)
	  joy_left();

	if (val & JPF_JOY_RIGHT)
	  joy_right();
}

void joystick_input(ULONG val)
{
	if ((val & JP_TYPE_MASK) == JP_TYPE_NOTAVAIL)
		return;
	if ((val & JP_TYPE_MASK) == JP_TYPE_UNKNOWN)
		return;
	if ((val & JP_TYPE_MASK) == JP_TYPE_MOUSE)
		return;

	if ((val & JP_TYPE_MASK) == JP_TYPE_JOYSTK)
	{
		joystick_directions(val);
		joystick_buttons(val);
	}

	if ((val & JP_TYPE_MASK) == JP_TYPE_GAMECTLR)
	{
		joystick_directions(val);
		joystick_buttons(val);
	}
}

// Shows the Properties window populating the information fields
void getItemInformation(void)
{
	char *title = NULL;
	DoMethod(app->LV_GamesList, MUIM_NList_GetEntry, MUIV_NList_GetEntry_Active, &title);
	if(isStringEmpty(title))
	{
		msg_box((const char*)GetMBString(MSG_SelectGameFromList));
		return;
	}

	slavesList *node = NULL;
	if (node = slavesListSearchByTitle(title, sizeof(char) * MAX_SLAVE_TITLE_SIZE))
	{
		char tmpStr[6];

		char *igameDataPath = malloc(sizeof(char) * MAX_PATH_SIZE);
		if(igameDataPath == NULL)
		{
			msg_box((const char*)GetMBString(MSG_NotEnoughMemory));
			return;
		}

		// This is used when the item data change and gets saved
		setSlavesListBuffer(node);

		set(app->STR_WI_Information_Title, MUIA_String_Contents, node->title);
		if(!isStringEmpty(node->user_title))
		{
			set(app->STR_WI_Information_Title, MUIA_String_Contents, node->user_title);
		}

		snprintf(tmpStr, sizeof(tmpStr), "%d", node->year);
		set(app->TX_WI_Information_Year, MUIA_Text_Contents, tmpStr);

		snprintf(tmpStr, sizeof(tmpStr), "%d", node->players);
		set(app->TX_WI_Information_Players, MUIA_Text_Contents, tmpStr);

		snprintf(tmpStr, sizeof(tmpStr), "%d", node->times_played);
		set(app->TX_WI_Information_TimesPlayed, MUIA_Text_Contents, tmpStr);

		set(app->TX_WI_Information_Chipset, MUIA_Text_Contents, node->chipset);

		set(app->CH_WI_Information_Favourite, MUIA_Selected, node->favourite);

		set(app->CH_WI_Information_Hidden, MUIA_Selected, node->hidden);


		// Clear the igame.data fields first
		set(app->TX_WI_Information_ReleasedBy, MUIA_Text_Contents, '\0');
		set(app->URL_WI_Information_Lemonamiga, MUIA_Urltext_Url, '\0');
		set(app->URL_WI_Information_Lemonamiga, MUIA_ShowMe, FALSE);
		set(app->URL_WI_Information_HOL, MUIA_Urltext_Url, '\0');
		set(app->URL_WI_Information_HOL, MUIA_ShowMe, FALSE);
		set(app->URL_WI_Information_Pouet, MUIA_Urltext_Url, '\0');
		set(app->URL_WI_Information_Pouet, MUIA_ShowMe, FALSE);

		if (current_settings->show_url_links)
		{
			set(app->GR_WI_Information_Links, MUIA_ShowMe, FALSE);
		}

		// Get the info from the igame.data file if that exists
		getParentPath(node->path, igameDataPath, sizeof(char) * MAX_PATH_SIZE);
		snprintf(igameDataPath, sizeof(char) * MAX_PATH_SIZE, "%s/%s", igameDataPath, DEFAULT_IGAMEDATA_FILE); // cppcheck-suppress sprintfOverlappingData
		if (check_path_exists(igameDataPath))
		{
			const BPTR fpigamedata = Open(igameDataPath, MODE_OLDFILE);
			if (fpigamedata)
			{
				int lineSize = 64;
				char *line = malloc(lineSize * sizeof(char));
				while (FGets(fpigamedata, line, lineSize) != NULL)
				{
					char **tokens = str_split(line, '=');
					if (tokens)
					{
						if (tokens[1] != NULL)
						{
							int tokenValueLen = strlen(tokens[1]);
							if (tokens[1][tokenValueLen - 1] == '\n')
							{
								tokens[1][tokenValueLen - 1] = '\0';
							}
							else
							{
								tokens[1][tokenValueLen] = '\0';
							}

							if(!strcmp(tokens[0], "by"))
							{
								set(app->TX_WI_Information_ReleasedBy, MUIA_Text_Contents, tokens[1]);
							}

							// Check if the MCC_URLText is available and disable the following code
							if (current_settings->show_url_links)
							{
								int urlBufferSize = sizeof(char) * 64;
								char *urlBuffer = malloc(urlBufferSize);
								int linksCnt = 0;

								if(!strcmp(tokens[0], "lemon") && !isStringEmpty(tokens[1]) && isNumeric(tokens[1]))
								{
									snprintf(urlBuffer, urlBufferSize, DEFAULT_LEMONAMIGA_URL, tokens[1]);
									set(app->URL_WI_Information_Lemonamiga, MUIA_Urltext_Url, urlBuffer);
									set(app->URL_WI_Information_Lemonamiga, MUIA_ShowMe, TRUE);
									linksCnt++;
								}

								if(!strcmp(tokens[0], "hol") && !isStringEmpty(tokens[1]) && isNumeric(tokens[1]))
								{
									snprintf(urlBuffer, urlBufferSize, DEFAULT_HOL_URL, tokens[1]);
									set(app->URL_WI_Information_HOL, MUIA_Urltext_Url, urlBuffer);
									set(app->URL_WI_Information_HOL, MUIA_ShowMe, TRUE);
									linksCnt++;
								}

								if(!strcmp(tokens[0], "pouet") && !isStringEmpty(tokens[1]) && isNumeric(tokens[1]))
								{
									snprintf(urlBuffer, urlBufferSize, DEFAULT_POUET_URL, tokens[1]);
									set(app->URL_WI_Information_Pouet, MUIA_Urltext_Url, urlBuffer);
									set(app->URL_WI_Information_Pouet, MUIA_ShowMe, TRUE);
									linksCnt++;
								}

								if (linksCnt > 0)
								{
									set(app->GR_WI_Information_Links, MUIA_ShowMe, TRUE);
								}

								free(urlBuffer);
								urlBuffer = NULL;
							}
						}

						for (int i = 0; *(tokens + i); i++)
						{
							free(*(tokens + i));
						}
						free(tokens);
					}
				}

				free(line);
				Close(fpigamedata);
			}
		}
		free(igameDataPath);

		//set the genre
		set(app->STR_WI_Information_Genre, MUIA_String_Contents, node->genre);

		set(app->WI_Information, MUIA_Window_Open, TRUE);
	}
}

void saveItemInformation(void)
{
	int hideSelection;
	char *buf = NULL;
	ULONG newpos;
	slavesList *node = getSlavesListBuffer();

	listChanged = TRUE;

	// Update the title
	get(app->STR_WI_Information_Title, MUIA_String_Contents, &buf);
	if (strncmp(node->title, buf, sizeof(char) * MAX_SLAVE_TITLE_SIZE))
	{
		strlcpy(node->user_title, buf, sizeof(node->user_title));
	}
	else if (strncmp(node->user_title, buf, sizeof(char) * MAX_SLAVE_TITLE_SIZE))
	{
		node->user_title[0] = '\0';
	}

	if (strncmp(node->title, buf, sizeof(char) * MAX_SLAVE_TITLE_SIZE) ||
		strncmp(node->user_title, buf, sizeof(char) * MAX_SLAVE_TITLE_SIZE))
	{
		set(app->LV_GamesList, MUIA_NList_Quiet, TRUE);
		DoMethod(app->LV_GamesList, MUIM_NList_Remove, MUIV_NList_Remove_Active);
		DoMethod(app->LV_GamesList,
			MUIM_NList_InsertSingle, node,
			MUIV_NList_Insert_Sorted);
		get(app->LV_GamesList, MUIA_NList_InsertPosition, &newpos);
		set(app->LV_GamesList, MUIA_NList_Active, newpos);
		set(app->LV_GamesList, MUIA_NList_Quiet, FALSE);
	}

	// Update the genre and if it is a new one, add it to the genres list
	get(app->STR_WI_Information_Genre, MUIA_String_Contents, &buf);
	strlcpy(node->genre, buf, sizeof(node->genre));
	genresList *newGenrePtr = addGenreInList(buf);
	if (newGenrePtr != NULL)
	{
		DoMethod(app->LV_GenresList, MUIM_List_InsertSingle, newGenrePtr->title, MUIV_List_Insert_Sorted);
		DoMethod(app->LV_WI_Information_Genre, MUIM_List_InsertSingle, newGenrePtr->title, MUIV_List_Insert_Sorted);
	}

	// Update favourite selection
	get(app->CH_WI_Information_Favourite, MUIA_Selected, &node->favourite);

	// Update hidden selection
	get(app->CH_WI_Information_Hidden, MUIA_Selected, &hideSelection);
	if (node->hidden != hideSelection)
	{
		node->hidden = hideSelection;
		set(app->LV_GamesList, MUIA_NList_Quiet, TRUE);
		DoMethod(app->LV_GamesList, MUIM_NList_Remove, MUIV_NList_Remove_Active);
		set(app->LV_GamesList, MUIA_NList_Quiet, FALSE);
	}
}
