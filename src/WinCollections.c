/*
  WinCollections.c
  Collections window for iGame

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

#include <libraries/mui.h>
#include <clib/alib_protos.h>
#include <proto/muimaster.h>
#include <proto/asl.h>

#ifdef __morphos__
#define SDI_TRAP_LIB
#endif
#include <SDI_hook.h>

#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#define iGame_NUMBERS
#include "iGame_strings.h"

#include "iGameExtern.h"
#include "iGameGUI.h"
#include "collections.h"
#include "fsfuncs.h"
#include "strfuncs.h"
#include "funcs.h"
#include "WinCollections.h"

extern struct ObjApp* app;
extern igame_settings *iGameSettings;

static char last_selected_path[MAX_PATH_SIZE] = "PROGDIR:";

/* PopASL StartHook - called before the file browser dialog opens */
HOOKPROTO(collections_popasl_start_hook, LONG, APTR, struct TagItem *tags)
{
	while (tags->ti_Tag) tags++;  // Find end

	tags->ti_Tag = ASLFR_InitialDrawer;
	tags->ti_Data = (ULONG)last_selected_path;
	tags++;

	tags->ti_Tag = TAG_END;

	return TRUE;
}
MakeStaticHook(CollectionsPopaslStartHook, collections_popasl_start_hook);

/* PopASL StopHook - called when the file browser dialog closes */
HOOKPROTO(collections_popasl_stop_hook, void, Object *pop, struct FileRequester *req)
{
	if (req && req->fr_Drawer)
	{
		char full_path[MAX_PATH_SIZE];

		/* Build full path from drawer and file */
		snprintf(full_path, sizeof(full_path), "%s", req->fr_Drawer);
		// getParentPath(req->fr_Drawer, full_path, sizeof(full_path));

		/* Populate the string field so collection_path_add_handler can use it */
		set(app->STR_CollectionRepoPath, MUIA_String_Contents, full_path);

		/* Store the selected path for next time the requester opens */
		strncpy(last_selected_path, req->fr_Drawer, MAX_PATH_SIZE - 1);

		// TODO: If I decide to use by default the parent path, the following can make the trick.
		// getParentPath(req->fr_Drawer, last_selected_path, sizeof(last_selected_path));

		last_selected_path[MAX_PATH_SIZE - 1] = '\0';
	}
}
MakeStaticHook(CollectionsPopaslStopHook, collections_popasl_stop_hook);

/* Add new collection */
static void collections_add_handler(void)
{
	/* Create collection struct */
	collection *new_col = (collection *)malloc(sizeof(collection));
	if (!new_col)
		return;

	memset(new_col, 0, sizeof(collection));
	/* The default name, as long as a name can be */
	strncpy(new_col->name, (const char *)GetMBString(MSG_DefaultCollectionName), MAX_COLLECTION_NAME_SIZE);
	new_col->scan_paths = NULL;
	new_col->is_default = 0;
	new_col->next = NULL;

	/* Add to registry */
	addCollectionToRegistry(new_col);

	/* Update UI */
	DoMethod(app->LV_Collections, MUIM_List_InsertSingle, new_col->name, MUIV_List_Insert_Bottom);
}

/* The list and the registry have the same order, so the selected collection is found by its position.
   Names can't be used, as they can be the same while the user types */
static collection *selected_collection(void)
{
	LONG index = MUIV_List_Active_Off;
	get(app->LV_Collections, MUIA_List_Active, &index);
	if (index < 0)
		return NULL;

	collection *col = getCollectionsHead();
	while (col && index-- > 0)
		col = col->next;

	return col;
}

/* Remove selected collection */
static void collections_remove_handler(void)
{
	collection *col = selected_collection();

	/* Don't delete if it's the active collection */
	if (!col || col == getActiveCollection())
		return;

	/* The registry must be updated before the list, as the list change selects another item */
	collection_remove(col);
	DoMethod(app->LV_Collections, MUIM_List_Remove, MUIV_List_Remove_Active);
}

/* Selection changed: update right-side details */
static void collections_select_handler(void)
{
	collection *col = selected_collection();

	if (!col)
	{
		/* Disable detail fields if no selection */
		set(app->STR_CollectionName, MUIA_Disabled, TRUE);
		set(app->CH_CollectionDefault, MUIA_Disabled, TRUE);
		set(app->LV_CollectionRepoPaths, MUIA_Disabled, TRUE);
		set(app->PA_CollectionRepoPath, MUIA_Disabled, TRUE);
		set(app->BT_CollectionPathAdd, MUIA_Disabled, TRUE);
		set(app->BT_CollectionPathRemove, MUIA_Disabled, TRUE);
		return;
	}

	/* Enable detail fields */
	set(app->STR_CollectionName, MUIA_Disabled, FALSE);
	set(app->CH_CollectionDefault, MUIA_Disabled, FALSE);
	set(app->LV_CollectionRepoPaths, MUIA_Disabled, FALSE);
	set(app->PA_CollectionRepoPath, MUIA_Disabled, FALSE);
	set(app->BT_CollectionPathAdd, MUIA_Disabled, FALSE);
	/* BT_CollectionPathRemove stays disabled until a path is selected */

	/* Update name and default fields, without triggering their handlers */
	nnset(app->STR_CollectionName, MUIA_String_Contents, col->name);
	nnset(app->CH_CollectionDefault, MUIA_Selected, col->is_default);

	/* Update repository paths list */
	DoMethod(app->LV_CollectionRepoPaths, MUIM_List_Clear);

	/* Use quiet mode for efficient batch insertion */
	set(app->LV_CollectionRepoPaths, MUIA_List_Quiet, TRUE);

	repos_list *repo = col->scan_paths;
	while (repo)
	{
		DoMethod(app->LV_CollectionRepoPaths, MUIM_List_InsertSingle, repo->repo, MUIV_List_Insert_Bottom);
		repo = repo->next;
	}

	/* Disable quiet mode and sort */
	set(app->LV_CollectionRepoPaths, MUIA_List_Quiet, FALSE);
	DoMethod(app->LV_CollectionRepoPaths, MUIM_List_Sort);

	/* Clear path selection so remove button stays disabled */
	set(app->LV_CollectionRepoPaths, MUIA_List_Active, MUIV_List_Active_Off);
}

/* Rename collection (on string field change) */
static void collections_rename_handler(void)
{
	char *new_name = NULL;
	collection *col = selected_collection();

	get(app->STR_CollectionName, MUIA_String_Contents, &new_name);

	if (!col || !new_name || !validate_collection_name(new_name))
		return;

	/* The list shows the name of the collection, so it only needs a redraw */
	strncpy(col->name, new_name, MAX_COLLECTION_NAME_SIZE);
	col->name[MAX_COLLECTION_NAME_SIZE] = '\0';
	DoMethod(app->LV_Collections, MUIM_List_Redraw, MUIV_List_Redraw_Active);
}

/* Update default status for selected collection */
static void collections_default_handler(void)
{
	int is_default = 0;
	collection *col = selected_collection();

	get(app->CH_CollectionDefault, MUIA_Selected, &is_default);

	if (!col)
		return;

	/* If setting this collection as default, unset all others */
	if (is_default)
	{
		for (collection *other = getCollectionsHead(); other != NULL; other = other->next)
			other->is_default = 0;
	}

	col->is_default = is_default;
}

/* Path selection changed: enable/disable remove button */
static void collection_path_select_handler(void)
{
	char *selected_path = NULL;
	DoMethod(app->LV_CollectionRepoPaths, MUIM_List_GetEntry, MUIV_List_GetEntry_Active, &selected_path);

	if (selected_path)
		set(app->BT_CollectionPathRemove, MUIA_Disabled, FALSE);
	else
		set(app->BT_CollectionPathRemove, MUIA_Disabled, TRUE);
}

/* Check if path already exists in collection's paths */
static int path_exists_in_collection(collection *col, const char *path)
{
	if (!col || !path)
		return 0;

	repos_list *repo = col->scan_paths;
	while (repo)
	{
		if (strcmp(repo->repo, path) == 0)
			return 1;
		repo = repo->next;
	}
	return 0;
}

/* Find insertion position for alphabetical ordering in MUI list */
/* Add path to selected collection */
static void collection_path_add_handler(void)
{
	char *repo_path = NULL;
	collection *col = selected_collection();

	get(app->STR_CollectionRepoPath, MUIA_String_Contents, &repo_path);

	if (!col || !repo_path || strlen(repo_path) == 0)
		return;

	char *buf = malloc(sizeof(char) * MAX_PATH_SIZE);
	if (!buf)
		return;

	/* Create repos_list node */
	repos_list *repo = (repos_list *)malloc(sizeof(repos_list));
	if (!repo)
	{
		free(buf);
		return;
	}

	/* Remove trailing slash if present */
	char *path_copy = malloc(strlen(repo_path) + 1);
	if (!path_copy)
	{
		free(repo);
		free(buf);
		return;
	}
	strcpy(path_copy, repo_path);
	if (strlen(path_copy) > 0 && path_copy[strlen(path_copy) - 1] == '/')
		path_copy[strlen(path_copy) - 1] = '\0';

	/* Get full path */
	getFullPath(path_copy, buf);
	strcpy(repo->repo, buf);
	if (isPathOnAssign(path_copy))
		strcpy(repo->repo, path_copy);

	free(path_copy);
	free(buf);

	/* Check if path already exists in collection */
	if (path_exists_in_collection(col, repo->repo))
	{
		msg_box(GetMBString(MSG_ERR_CollectionPathExists));
		free(repo);
		return;
	}

	/* Add to collection's scan_paths at end */
	repo->next = NULL;
	if (col->scan_paths == NULL)
	{
		col->scan_paths = repo;
	}
	else
	{
		repos_list *tail = col->scan_paths;
		while (tail->next != NULL)
			tail = tail->next;
		tail->next = repo;
	}

	/* Update UI and sort */
	DoMethod(app->LV_CollectionRepoPaths, MUIM_List_InsertSingle, repo->repo, MUIV_List_Insert_Bottom);
	DoMethod(app->LV_CollectionRepoPaths, MUIM_List_Sort);

	/* Clear path input */
	set(app->STR_CollectionRepoPath, MUIA_String_Contents, "");
}

/* Remove selected path from collection */
static void collection_path_remove_handler(void)
{
	char *path = NULL;
	collection *col = selected_collection();

	DoMethod(app->LV_CollectionRepoPaths, MUIM_List_GetEntry, MUIV_List_GetEntry_Active, &path);

	if (!col || !path)
		return;

	/* Find and remove path from collection's scan_paths */
	repos_list *current = col->scan_paths;
	repos_list *prev = NULL;

	while (current)
	{
		if (strcmp(current->repo, path) == 0)
		{
			if (prev)
				prev->next = current->next;
			else
				col->scan_paths = current->next;

			/* The list entry is removed first, as it points to the path */
			DoMethod(app->LV_CollectionRepoPaths, MUIM_List_Remove, MUIV_List_Remove_Active);
			free(current);
			return;
		}

		prev = current;
		current = current->next;
	}
}

/* Save all collections to prefs file and close window */
static void save_collections(void)
{
	/* A new or renamed collection can't take the name of an existing CSV */
	char conflict[MAX_FILENAME_PREFIX_SIZE + 8];
	if (!collection_check_csv_names(conflict, sizeof(conflict)))
	{
		char msg[128];
		snprintf(msg, sizeof(msg), (const char*)GetMBString(MSG_ERR_CollectionCsvExists), conflict);
		msg_box(msg);
		return;
	}

	/* The collections are saved first, so if it fails nothing else has changed */
	if (!save_collections_prefs())
	{
		msg_box((const char*)GetMBString(MSG_ERR_SaveFile));
		return;
	}

	/* Rename/delete the CSV files of renamed/removed collections */
	collection_apply_csv_changes();

	/* Save only the default collection in igame.prefs. The rest of the settings can have changes
	   that were used but not saved, and those must not be saved from here */
	collection *default_col = NULL;
	for (collection *col = getCollectionsHead(); col != NULL; col = col->next)
	{
		if (col->is_default)
		{
			default_col = col;
			break;
		}
	}

	strncpy(iGameSettings->default_collection, default_col ? default_col->name : "", MAX_COLLECTION_NAME_SIZE);
	iGameSettings->default_collection[MAX_COLLECTION_NAME_SIZE] = '\0';
	if (!settings_write_value("default_collection", iGameSettings->default_collection))
		msg_box((const char*)GetMBString(MSG_ERR_SaveFile));

	/* Names or the list of collections may have changed */
	collection_menu_rebuild();
	collection_update_window_title();

	collection_snapshot_commit();
	set(app->WI_Collections, MUIA_Window_Open, FALSE);
}

/* Cancel and close request: reverts every change made in the window */
static void collections_cancel_handler(void)
{
	/* The lists point to data that is about to change */
	DoMethod(app->LV_CollectionRepoPaths, MUIM_List_Clear);
	DoMethod(app->LV_Collections, MUIM_List_Clear);

	collection_snapshot_restore();
	set(app->WI_Collections, MUIA_Window_Open, FALSE);
}

/* Fills the window with the collections and opens it */
void collections_window_open(void)
{
	collection_snapshot_begin();

	DoMethod(app->LV_CollectionRepoPaths, MUIM_List_Clear);
	DoMethod(app->LV_Collections, MUIM_List_Clear);

	for (const collection *col = getCollectionsHead(); col != NULL; col = col->next)
		DoMethod(app->LV_Collections, MUIM_List_InsertSingle, col->name, MUIV_List_Insert_Bottom);

	set(app->LV_Collections, MUIA_List_Active, MUIV_List_Active_Off);
	set(app->WI_Collections, MUIA_Window_Open, TRUE);
}

/* Create Collections window UI */
APTR getCollectionsWindow(struct ObjApp *object)
{

	/* Create String object for path input first */
	object->STR_CollectionRepoPath = String("", MAX_PATH_SIZE);

	/* Create PopaslObject */
	object->PA_CollectionRepoPath = PopaslObject,
		MUIA_Popasl_Type, ASL_FileRequest,
		MUIA_Popasl_StartHook, &CollectionsPopaslStartHook,
		MUIA_Popasl_StopHook, &CollectionsPopaslStopHook,
		MUIA_Popstring_String, object->STR_CollectionRepoPath,
		MUIA_Popstring_Button, PopButton(MUII_PopDrawer),
		ASLFR_TitleText, GetMBString(MSG_SelectDir),
		ASLFR_DrawersOnly, TRUE,
		MUIA_Disabled, TRUE,
	End;

	return WindowObject,
		MUIA_Window_Title, (ULONG)GetMBString(MSG_WI_Collections),
		MUIA_Window_ID, MAKE_ID('C', 'O', 'L', '1'),
		MUIA_HelpNode, "WINCOLL",
		WindowContents, VGroup,

			/* Main layout: left side (collections list) + right side (details) */
			Child, HGroup,
				MUIA_Weight, 50,

				/* LEFT SIDE: Collections Listview */
				Child, VGroup,
					MUIA_Weight, 20,
					Child, TextObject,
						MUIA_Text_Contents, (ULONG)GetMBString(MSG_LA_Collections),
					End,
					Child, object->LV_Collections = ListviewObject,
						MUIA_Listview_List, ListObject,
							InputListFrame,
							MUIA_List_AutoVisible, TRUE,
						End,
						MUIA_Weight, 100,
					End,

					/* Add/Remove buttons */
					Child, HGroup, MUIA_Group_SameSize, FALSE,
						Child, object->BT_CollectionsAdd = SimpleButton((STRPTR)GetMBString(MSG_BT_CollectionsAdd)),
						Child, object->BT_CollectionsRemove = SimpleButton((STRPTR)GetMBString(MSG_BT_CollectionsRemove)),
						Child, HVSpace,
					End,
				End,

				Child, BalanceObject,
				End,

				/* RIGHT SIDE: Collection details */
				Child, VGroup,
					MUIA_Weight, 80,

					/* Collection name */
					Child, TextObject,
						MUIA_Text_Contents, (ULONG)GetMBString(MSG_LA_CollectionName),
					End,
					Child, object->STR_CollectionName = StringObject,
						MUIA_Frame, MUIV_Frame_String,
						MUIA_String_MaxLen, MAX_COLLECTION_NAME_SIZE,
						MUIA_Disabled, TRUE,
					End,

					/* Default checkbox */
					Child, HGroup,
						Child, object->CH_CollectionDefault = CheckMark(FALSE),
						Child, TextObject,
							MUIA_Text_Contents, (ULONG)GetMBString(MSG_CH_CollectionDefault),
						End,
					End,

					/* Repository paths list */
					// Child, TextObject,
					// 	MUIA_Text_Contents, (ULONG)GetMBString(MSG_LA_CollectionPaths),
					// End,
					Child, GroupObject,
						MUIA_Weight, 100,
						MUIA_Frame, MUIV_Frame_Group,
						MUIA_FrameTitle, GetMBString(MSG_LA_CollectionPaths),
						Child, object->LV_CollectionRepoPaths = ListviewObject,
							MUIA_Listview_List, ListObject,
								InputListFrame,
								MUIA_List_AutoVisible, TRUE,
							End,
							MUIA_Weight, 80,
							MUIA_Disabled, TRUE,
						End,

						/* Path input and selector */
						Child, HGroup, MUIA_Group_SameSize, FALSE,
							Child, object->PA_CollectionRepoPath,
						End,

						/* Add/Remove path buttons */
						Child, HGroup, MUIA_Group_SameSize, FALSE,
							Child, object->BT_CollectionPathAdd = SimpleButton((STRPTR)GetMBString(MSG_BT_CollectionPathAdd)),
							Child, object->BT_CollectionPathRemove = SimpleButton((STRPTR)GetMBString(MSG_BT_CollectionPathRemove)),
							Child, HVSpace,
						End,
					End,
				End,
			End,

			/* Separator */
			Child, MUI_MakeObject(MUIO_HBar, 4),

			/* OK/Cancel buttons */
			Child, HGroup, MUIA_Group_SameSize, TRUE,
				Child, object->BT_CollectionsOK = MUI_MakeObject(MUIO_Button, (STRPTR)GetMBString(MSG_BT_CollectionsSAVE)),
				Child, object->BT_CollectionsCancel = MUI_MakeObject(MUIO_Button, (STRPTR)GetMBString(MSG_BT_CollectionsCancel)),
			End,
		End,
	End;
}

/* Hook setup */
void setCollectionsWindowMethods(struct ObjApp *object)
{
	MakeStaticHook(CollectionsAddHook, collections_add_handler);
	MakeStaticHook(CollectionsRemoveHook, collections_remove_handler);
	MakeStaticHook(CollectionsSelectHook, collections_select_handler);
	MakeStaticHook(CollectionsRenameHook, collections_rename_handler);
	MakeStaticHook(CollectionsDefaultHook, collections_default_handler);
	MakeStaticHook(CollectionPathAddHook, collection_path_add_handler);
	MakeStaticHook(CollectionPathRemoveHook, collection_path_remove_handler);
	MakeStaticHook(CollectionPathSelectHook, collection_path_select_handler);
	MakeStaticHook(CollectionsSaveHook, save_collections);
	MakeStaticHook(CollectionsCancelHook, collections_cancel_handler);

	/* Initialize path remove button as disabled (until path selected) */
	set(object->BT_CollectionPathRemove, MUIA_Disabled, TRUE);

	/* Initialize add path button as disabled (until collection selected) */
	set(object->BT_CollectionPathAdd, MUIA_Disabled, TRUE);

	/* Initialize default checkbox as disabled (until collection selected) */
	set(object->CH_CollectionDefault, MUIA_Disabled, TRUE);

	/* Window close request (X button) */
	DoMethod(object->WI_Collections,
		MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
		object->App, 2,
		MUIM_CallHook, &CollectionsCancelHook
	);

	/* Add button */
	DoMethod(object->BT_CollectionsAdd,
		MUIM_Notify, MUIA_Pressed, FALSE,
		object->App, 2,
		MUIM_CallHook, &CollectionsAddHook
	);

	/* Remove button */
	DoMethod(object->BT_CollectionsRemove,
		MUIM_Notify, MUIA_Pressed, FALSE,
		object->App, 2,
		MUIM_CallHook, &CollectionsRemoveHook
	);

	/* Collection selection change */
	DoMethod(object->LV_Collections,
		MUIM_Notify, MUIA_List_Active, MUIV_EveryTime,
		MUIV_Notify_Self, 2,
		MUIM_CallHook, &CollectionsSelectHook
	);

	/* Collection name edit */
	DoMethod(object->STR_CollectionName,
		MUIM_Notify, MUIA_String_Contents, MUIV_EveryTime,
		object->App, 2,
		MUIM_CallHook, &CollectionsRenameHook
	);

	/* Default checkbox change */
	DoMethod(object->CH_CollectionDefault,
		MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
		object->App, 2,
		MUIM_CallHook, &CollectionsDefaultHook
	);

	/* Add path button */
	DoMethod(object->BT_CollectionPathAdd,
		MUIM_Notify, MUIA_Pressed, FALSE,
		object->App, 2,
		MUIM_CallHook, &CollectionPathAddHook
	);

	/* Remove path button */
	DoMethod(object->BT_CollectionPathRemove,
		MUIM_Notify, MUIA_Pressed, FALSE,
		object->App, 2,
		MUIM_CallHook, &CollectionPathRemoveHook
	);

	/* Path selection change: enable/disable remove button */
	DoMethod(object->LV_CollectionRepoPaths,
		MUIM_Notify, MUIA_List_Active, MUIV_EveryTime,
		MUIV_Notify_Self, 2,
		MUIM_CallHook, &CollectionPathSelectHook
	);

	/* OK button: save, and close if it succeeds */
	DoMethod(object->BT_CollectionsOK,
		MUIM_Notify, MUIA_Pressed, FALSE,
		object->App, 2,
		MUIM_CallHook, &CollectionsSaveHook
	);

	/* Cancel button: revert the changes and close */
	DoMethod(object->BT_CollectionsCancel,
		MUIM_Notify, MUIA_Pressed, FALSE,
		object->App, 2,
		MUIM_CallHook, &CollectionsCancelHook
	);
}
