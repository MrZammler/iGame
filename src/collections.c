/*
  collections.c
  Collections management functions for iGame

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
#include <libraries/gadtools.h>
#include <clib/alib_protos.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/muimaster.h>

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>

#define iGame_NUMBERS
#include "iGame_strings.h"

#include "iGameExtern.h"
#include "iGameGUI.h"
#include "collections.h"
#include "funcs.h"
#include "slavesList.h"
#include "genresList.h"
#include "fsfuncs.h"
#include "strfuncs.h"

/* Not in the MUI 3.8 headers (MUI 3.9+/4/5) */
#ifndef MUIM_Menustrip_InitChange
#define MUIM_Menustrip_InitChange 0x8042dcd9
#define MUIM_Menustrip_ExitChange 0x8042ce4d
#endif

extern struct ObjApp* app;

static collection *collectionsHead = NULL;
static collection *collectionsTail = NULL;
static collection *activeCollection = NULL;

/* CSV files of removed collections, deleted when the setup window is saved */
typedef struct pendingCsv
{
	char name[MAX_COLLECTION_NAME_SIZE + 1];
	struct pendingCsv *next;
} pendingCsv;

static pendingCsv *pendingDeletes = NULL;

/* Snapshot of the collections taken when the setup window opens, so Cancel can revert the changes */
typedef struct snapEntry
{
	collection *node;
	char name[MAX_COLLECTION_NAME_SIZE + 1];
	char prefix[MAX_COLLECTION_NAME_SIZE + 1];
	int is_default;
	repos_list *paths;
	struct snapEntry *next;
} snapEntry;

static snapEntry *snapshot = NULL;
static BOOL snapshotActive = FALSE;

/* The menu items hold a copy of the name, so they can be matched after a rename/remove. Their ids are MENU_COLLECTION_ITEM_BASE + index */
static struct NewMenu menuTable[MAX_MENU_COLLECTIONS + 2];
static char menuTitles[MAX_MENU_COLLECTIONS][MAX_COLLECTION_NAME_SIZE + 1];
static int menuCount = 0;

collection *getActiveCollection(void)
{
	return activeCollection;
}

void setActiveCollection(collection *col)
{
	activeCollection = col;
}

collection *getCollectionsHead(void)
{
	return collectionsHead;
}

void addCollectionToRegistry(collection *node)
{
	if (node != NULL)
	{
		node->next = NULL;
		if (collectionsHead == NULL)
		{
			collectionsHead = node;
			collectionsTail = node;
		}
		else
		{
			collectionsTail->next = node;
			collectionsTail = node;
		}
	}
}

void removeCollectionFromRegistry(collection *node)
{
	if (node == NULL) return;
	if (node == collectionsHead)
	{
		collectionsHead = node->next;
		if (collectionsHead == NULL) collectionsTail = NULL;
	}
	else
	{
		collection *curr = collectionsHead;
		while (curr != NULL && curr->next != node) curr = curr->next;
		if (curr != NULL)
		{
			curr->next = node->next;
			if (node == collectionsTail) collectionsTail = curr;
		}
	}
}

void initCollectionsRegistry(void)
{
	collectionsHead = NULL;
	collectionsTail = NULL;
	activeCollection = NULL;
}

static void free_paths(repos_list *p)
{
	while (p)
	{
		repos_list *next = p->next;
		free(p);
		p = next;
	}
}

void cleanupCollectionsRegistry(void)
{
	while (pendingDeletes)
	{
		pendingCsv *next = pendingDeletes->next;
		free(pendingDeletes);
		pendingDeletes = next;
	}

	collection *curr = collectionsHead;
	while (curr != NULL)
	{
		collection *next = curr->next;
		free_paths(curr->scan_paths);
		free(curr);
		curr = next;
	}
	collectionsHead = NULL;
	collectionsTail = NULL;
	activeCollection = NULL;
}

/* Canonicalize collection name: spaces->underscores, lowercase, safe chars only */
BOOL canonicalize_collection_name(const char *name, char *result, int result_size)
{
	if (!name || !result || result_size < 2)
		return FALSE;

	int src_idx = 0, dst_idx = 0;
	while (name[src_idx] && dst_idx < result_size - 1)
	{
		char c = name[src_idx];
		if (isalnum((unsigned char)c))
		{
			result[dst_idx++] = tolower((unsigned char)c);
		}
		else if (c == ' ')
		{
			result[dst_idx++] = '_';
		}
		/* Skip other special characters */
		src_idx++;
	}
	result[dst_idx] = '\0';

	return dst_idx > 0;  /* At least one char survived */
}

/* Validate collection name */
BOOL validate_collection_name(const char *name)
{
	if (!name || strlen(name) == 0 || strlen(name) > MAX_COLLECTION_NAME_SIZE)
		return FALSE;

	/* At least one alphanumeric character */
	for (int i = 0; name[i]; i++)
	{
		if (isalnum((unsigned char)name[i]))
			return TRUE;
	}

	return FALSE;
}

static void csv_path_from_prefix(const char *prefix, char *result_path, int result_size)
{
	snprintf(result_path, result_size, "PROGDIR:%s.csv", prefix);
}

/* The CSV is the one saved in collections.prefs, so an unsaved rename doesn't create a new file */
void build_collection_csv_path(const collection *col, char *result_path, int result_size)
{
	char prefix[MAX_FILENAME_PREFIX_SIZE];

	if (isStringEmpty(col->filename_prefix))
		canonicalize_collection_name(col->name, prefix, sizeof(prefix));
	else
		strcpy(prefix, col->filename_prefix);

	csv_path_from_prefix(prefix, result_path, result_size);
}

void collection_queue_csv_delete(const collection *col)
{
	if (isStringEmpty(col->filename_prefix))
		return;  /* Never saved, so there is no CSV */

	pendingCsv *p = (pendingCsv *)malloc(sizeof(pendingCsv));
	if (!p)
		return;

	strcpy(p->name, col->filename_prefix);
	p->next = pendingDeletes;
	pendingDeletes = p;
}

static BOOL csv_delete_is_pending(const char *prefix)
{
	for (const pendingCsv *p = pendingDeletes; p != NULL; p = p->next)
	{
		if (strcmp(p->name, prefix) == 0)
			return TRUE;
	}
	return FALSE;
}

/*
 * Checks that the new or renamed collections can have a CSV: no other collection may
 * canonicalise to the same name, and no CSV with that name may exist, unless it is about
 * to be deleted. On failure, conflict gets the filename.
 */
BOOL collection_check_csv_names(char *conflict, int conflict_size)
{
	char prefix[MAX_FILENAME_PREFIX_SIZE], other[MAX_FILENAME_PREFIX_SIZE], path[MAX_PATH_SIZE];

	for (const collection *col = collectionsHead; col != NULL; col = col->next)
	{
		canonicalize_collection_name(col->name, prefix, sizeof(prefix));

		for (const collection *o = col->next; o != NULL; o = o->next)
		{
			canonicalize_collection_name(o->name, other, sizeof(other));
			if (strcmp(prefix, other) == 0)
			{
				snprintf(conflict, conflict_size, "%s.csv", prefix);
				return FALSE;
			}
		}

		if (strcmp(col->filename_prefix, prefix) == 0)
			continue;  /* Its own CSV */

		csv_path_from_prefix(prefix, path, sizeof(path));
		if (check_path_exists(path) && !csv_delete_is_pending(prefix))
		{
			snprintf(conflict, conflict_size, "%s.csv", prefix);
			return FALSE;
		}
	}

	return TRUE;
}

/* Called on Save: deletes the CSVs of removed collections and renames the ones of renamed collections */
void collection_apply_csv_changes(void)
{
	char prefix[MAX_FILENAME_PREFIX_SIZE], old_path[MAX_PATH_SIZE], new_path[MAX_PATH_SIZE];

	while (pendingDeletes)
	{
		pendingCsv *next = pendingDeletes->next;
		csv_path_from_prefix(pendingDeletes->name, old_path, sizeof(old_path));
		deleteFile(old_path);
		free(pendingDeletes);
		pendingDeletes = next;
	}

	for (collection *col = collectionsHead; col != NULL; col = col->next)
	{
		canonicalize_collection_name(col->name, prefix, sizeof(prefix));

		if (strcmp(col->filename_prefix, prefix) == 0)
			continue;

		if (!isStringEmpty(col->filename_prefix))
		{
			csv_path_from_prefix(col->filename_prefix, old_path, sizeof(old_path));
			csv_path_from_prefix(prefix, new_path, sizeof(new_path));

			/* If the rename fails, the collection keeps using its old file */
			if (check_path_exists(old_path) && !Rename((CONST_STRPTR)old_path, (CONST_STRPTR)new_path))
				continue;
		}

		strncpy(col->filename_prefix, prefix, MAX_COLLECTION_NAME_SIZE);
		col->filename_prefix[MAX_COLLECTION_NAME_SIZE] = '\0';
	}
}

static repos_list *copy_paths(const repos_list *src)
{
	repos_list *head = NULL, *tail = NULL;

	for (; src != NULL; src = src->next)
	{
		repos_list *p = (repos_list *)malloc(sizeof(repos_list));
		if (!p)
			break;

		memcpy(p, src, sizeof(repos_list));
		p->next = NULL;
		if (tail)
			tail->next = p;
		else
			head = p;
		tail = p;
	}

	return head;
}

static void free_snapshot(void)
{
	while (snapshot)
	{
		snapEntry *next = snapshot->next;
		free_paths(snapshot->paths);
		free(snapshot);
		snapshot = next;
	}
	snapshotActive = FALSE;
}

static BOOL snapshot_has(const collection *node)
{
	for (const snapEntry *e = snapshot; e != NULL; e = e->next)
	{
		if (e->node == node)
			return TRUE;
	}
	return FALSE;
}

static BOOL registry_has(const collection *node)
{
	for (const collection *c = collectionsHead; c != NULL; c = c->next)
	{
		if (c == node)
			return TRUE;
	}
	return FALSE;
}

void collection_snapshot_begin(void)
{
	if (snapshotActive)
		return;  /* The setup window is already open */

	snapEntry *tail = NULL;
	for (const collection *col = collectionsHead; col != NULL; col = col->next)
	{
		snapEntry *e = (snapEntry *)calloc(1, sizeof(snapEntry));
		if (!e)
		{
			free_snapshot();  /* No memory: the changes can't be reverted */
			return;
		}

		e->node = (collection *)col;
		strcpy(e->name, col->name);
		strcpy(e->prefix, col->filename_prefix);
		e->is_default = col->is_default;
		e->paths = copy_paths(col->scan_paths);

		if (tail)
			tail->next = e;
		else
			snapshot = e;
		tail = e;
	}

	snapshotActive = TRUE;
}

/* Cancel: brings back the collections as they were when the snapshot was taken */
void collection_snapshot_restore(void)
{
	if (!snapshotActive)
		return;

	/* Collections added in the window go away */
	collection *col = collectionsHead;
	while (col)
	{
		collection *next = col->next;
		if (!snapshot_has(col))
		{
			free_paths(col->scan_paths);
			free(col);
		}
		col = next;
	}

	/* The original ones, including the removed, come back in their order */
	collectionsHead = NULL;
	collectionsTail = NULL;
	for (snapEntry *e = snapshot; e != NULL; e = e->next)
	{
		collection *n = e->node;
		strcpy(n->name, e->name);
		strcpy(n->filename_prefix, e->prefix);
		n->is_default = e->is_default;
		free_paths(n->scan_paths);
		n->scan_paths = e->paths;
		e->paths = NULL;
		addCollectionToRegistry(n);
	}

	while (pendingDeletes)
	{
		pendingCsv *next = pendingDeletes->next;
		free(pendingDeletes);
		pendingDeletes = next;
	}

	free_snapshot();
}

/* Save: the removed collections can finally be freed */
void collection_snapshot_commit(void)
{
	if (!snapshotActive)
		return;

	for (const snapEntry *e = snapshot; e != NULL; e = e->next)
	{
		if (!registry_has(e->node))
		{
			free_paths(e->node->scan_paths);
			free(e->node);
		}
	}

	free_snapshot();
}

/* Removes a collection and queues its CSV for deletion on Save. It is freed on Save, so Cancel can bring it back */
void collection_remove(collection *col)
{
	collection_queue_csv_delete(col);
	removeCollectionFromRegistry(col);

	if (!snapshotActive)
	{
		free_paths(col->scan_paths);
		free(col);
	}
}

/* Load collections from prefs file into registry */
void load_collections_prefs(void)
{
	FILE *fp = fopen(DEFAULT_COLLECTIONS_FILE, "r");
	if (!fp)
		return;  /* No prefs file yet (first run); migration created Default */

	char line[PREFS_SECTION_MAX_SIZE];
	collection *current_col = NULL;
	repos_list *last_repo = NULL;

	while (fgets(line, sizeof(line), fp))
	{
		/* A line longer than the buffer is cut, and the rest of it is skipped.
		   Otherwise the rest would be read as another line */
		size_t len = strlen(line);
		BOOL cut = FALSE;
		if (len > 0 && line[len - 1] != '\n' && !feof(fp))
		{
			int ch;
			cut = TRUE;
			while ((ch = fgetc(fp)) != '\n' && ch != EOF)
				;
		}

		/* Remove trailing newline */
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
			line[--len] = '\0';

		/* Skip empty lines and comments */
		if (line[0] == '\0' || line[0] == ';')
			continue;

		/* Section header: [CollectionName]. If the line was cut, its end is not there */
		const char *name_end = (line[0] == '[') ? strchr(line + 1, ']') : NULL;
		if (line[0] == '[' && (name_end || cut))
		{
			/* Extract collection name from [Name], up to the size a name can have */
			char col_name[MAX_COLLECTION_NAME_SIZE + 1];
			size_t name_len = name_end ? (size_t)(name_end - line) - 1 : strlen(line) - 1;
			if (name_len > MAX_COLLECTION_NAME_SIZE)
				name_len = MAX_COLLECTION_NAME_SIZE;
			memcpy(col_name, line + 1, name_len);
			col_name[name_len] = '\0';

			/* A section without a usable name is skipped, together with its paths */
			current_col = NULL;
			last_repo = NULL;
			if (!validate_collection_name(col_name))
				continue;

			/* Create new collection */
			current_col = (collection *)malloc(sizeof(collection));
			if (!current_col)
				continue;

			memset(current_col, 0, sizeof(collection));
			strncpy(current_col->name, col_name, MAX_COLLECTION_NAME_SIZE);
			current_col->name[MAX_COLLECTION_NAME_SIZE] = '\0';
			canonicalize_collection_name(col_name, current_col->filename_prefix, sizeof(current_col->filename_prefix));
			current_col->is_default = 0;
			current_col->next = NULL;

			addCollectionToRegistry(current_col);
			last_repo = NULL;
		}
		/* Repository path (any other line under a section) */
		else if (current_col && line[0] != '\0')
		{
			/* Treat as repository path; create repos_list node */
			repos_list *repo = (repos_list *)malloc(sizeof(repos_list));
			if (!repo)
				continue;

			strncpy(repo->repo, line, sizeof(repo->repo) - 1);
			repo->repo[sizeof(repo->repo) - 1] = '\0';

			/* Append to collection's scan_paths, keeping the file order */
			repo->next = NULL;
			if (last_repo)
				last_repo->next = repo;
			else
				current_col->scan_paths = repo;
			last_repo = repo;
		}
	}

	fclose(fp);
}

/* Save all collections to prefs file (atomic rewrite) */
BOOL save_collections_prefs(void)
{
	char tmp_file[MAX_PATH_SIZE];
	snprintf(tmp_file, sizeof(tmp_file), "%s.tmp", DEFAULT_COLLECTIONS_FILE);

	FILE *fp = fopen(tmp_file, "w");
	if (!fp)
		return FALSE;  /* Error; could not create/write file */

	collection *col = getCollectionsHead();
	while (col)
	{
		/* Write section header */
		fprintf(fp, "[%s]\n", col->name);

		/* Write repository paths */
		repos_list *repo = col->scan_paths;
		while (repo)
		{
			fprintf(fp, "%s\n", repo->repo);
			repo = repo->next;
		}

		fprintf(fp, "\n");  /* Blank line between sections */
		col = col->next;
	}

	/* The old file is replaced only when the new one is complete */
	BOOL saved = !ferror(fp);
	if (fclose(fp) != 0)
		saved = FALSE;

	if (saved)
		saved = replaceFile(tmp_file, DEFAULT_COLLECTIONS_FILE);

	if (!saved)
		deleteFile(tmp_file);

	return saved;
}

/* "iGame - <collection>", or just "iGame" when no collection is active */
void collection_update_window_title(void)
{
	/* MUI keeps the pointer to the title, so the buffer must outlive the call */
	static char windowTitle[MAX_WINDOW_TITLE_SIZE];

	const collection *col = getActiveCollection();
	const char *base = (const char *)GetMBString(MSG_WI_MainWindow);

	if (col)
		snprintf(windowTitle, sizeof(windowTitle), "%s - %s", base, col->name);
	else
		snprintf(windowTitle, sizeof(windowTitle), "%s", base);

	set(app->WI_MainWindow, MUIA_Window_Title, windowTitle);
}

static void collection_menu_update_scan(void)
{
	const collection *active = getActiveCollection();

	/* Scanning needs a loaded collection with paths */
	Object *strip = NULL;
	get(app->WI_MainWindow, MUIA_Window_Menustrip, &strip);
	Object *scan = strip ? (Object *)DoMethod(strip, MUIM_FindUData, MENU_SCAN) : NULL;
	if (scan)
		set(scan, MUIA_Menuitem_Enabled, active != NULL && active->scan_paths != NULL);
}

/*
 * Rebuilds the collection items of the Collections menu (max MAX_MENU_COLLECTIONS).
 * They are radio items, made through a menu table like the rest of the items, and moved to the real menu.
 */
void collection_menu_rebuild(void)
{
	Object *strip = NULL;
	get(app->WI_MainWindow, MUIA_Window_Menustrip, &strip);
	if (!strip)
		return;

	Object *menu = (Object *)DoMethod(strip, MUIM_FindUData, MENU_COLLECTIONS);
	if (!menu)
		return;

	/* Items can only be added or removed in the exchange state, so MUI can relayout the menu afterwards.
	   Older MUI versions don't know it and just return 0 */
	const BOOL changing = DoMethod(strip, MUIM_Menustrip_InitChange);

	for (int i = 0; i < menuCount; i++)
	{
		Object *item = (Object *)DoMethod(strip, MUIM_FindUData, MENU_COLLECTION_ITEM_BASE + i);
		if (item)
		{
			DoMethod(menu, MUIM_Family_Remove, item);
			MUI_DisposeObject(item);
		}
	}
	menuCount = 0;

	const collection *active = getActiveCollection();
	int count = 0;
	for (const collection *col = getCollectionsHead(); col != NULL && count < MAX_MENU_COLLECTIONS; col = col->next)
	{
		strncpy(menuTitles[count], col->name, MAX_COLLECTION_NAME_SIZE);
		menuTitles[count][MAX_COLLECTION_NAME_SIZE] = '\0';
		count++;
	}

	if (count > 0)
	{
		/* Bits of the items of the collections, to exclude each other (item numbers of the menu) */
		const ULONG allBits = ((1UL << count) - 1) << MENU_COLLECTIONS_FIXED_ITEMS;

		memset(menuTable, 0, sizeof(menuTable));
		menuTable[0].nm_Type = NM_TITLE;
		menuTable[0].nm_Label = (STRPTR)"Collections";
		menuTable[0].nm_UserData = (APTR)(MENU_COLLECTION_ITEM_BASE + MAX_MENU_COLLECTIONS);

		for (int i = 0; i < count; i++)
		{
			menuTable[i + 1].nm_Type = NM_ITEM;
			menuTable[i + 1].nm_Label = (STRPTR)menuTitles[i];
			menuTable[i + 1].nm_Flags = CHECKIT | (active && strcmp(menuTitles[i], active->name) == 0 ? CHECKED : 0);
			menuTable[i + 1].nm_MutualExclude = allBits & ~(1UL << (MENU_COLLECTIONS_FIXED_ITEMS + i));
			menuTable[i + 1].nm_UserData = (APTR)(MENU_COLLECTION_ITEM_BASE + i);
		}
		menuTable[count + 1].nm_Type = NM_END;

		Object *tmpStrip = MUI_MakeObject(MUIO_MenustripNM, menuTable, 0);
		if (tmpStrip)
		{
			Object *tmpMenu = (Object *)DoMethod(tmpStrip, MUIM_FindUData, MENU_COLLECTION_ITEM_BASE + MAX_MENU_COLLECTIONS);
			if (tmpMenu)
			{
				DoMethod(tmpMenu, MUIM_Family_Transfer, menu);
				menuCount = count;
			}
			MUI_DisposeObject(tmpStrip);
		}

		/* The items of the menu table return their id by themselves, but make sure of it */
		for (int i = 0; i < menuCount; i++)
		{
			Object *item = (Object *)DoMethod(strip, MUIM_FindUData, MENU_COLLECTION_ITEM_BASE + i);
			if (item)
				DoMethod(item, MUIM_Notify, MUIA_Menuitem_Trigger, MUIV_EveryTime,
					app->App, 2, MUIM_Application_ReturnID, MENU_COLLECTION_ITEM_BASE + i);
		}
	}

	collection_menu_update_scan();

	if (changing)
		DoMethod(strip, MUIM_Menustrip_ExitChange);
}

void collection_switch_by_menu_index(int index)
{
	if (index < 0 || index >= menuCount)
		return;

	collection *col = getCollectionsHead();
	while (col)
	{
		if (strcmp(col->name, menuTitles[index]) == 0)
		{
			collection_switch(col);
			return;
		}
		col = col->next;
	}
}

/* Switch to a different collection */
void collection_switch(collection *newCollection)
{
	if (!newCollection || newCollection == activeCollection)
		return;

	/* Freeze UI */
	set(app->WI_MainWindow, MUIA_Window_Sleep, TRUE);

	/* Save the open collection, if it has changes */
	save_list_if_changed();

	setActiveCollection(newCollection);

	setStatusText(GetMBString(MSG_LoadingSavedList));
	collection_reload_lists();

	collection_update_window_title();
	collection_menu_rebuild();

	/* Unfreeze UI */
	set(app->WI_MainWindow, MUIA_Window_Sleep, FALSE);
}
