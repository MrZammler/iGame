/*
  migrate.c
  Migration functions for iGame v2 to v3 collections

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
#include <proto/exec.h>

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "iGameExtern.h"
#include "collections.h"
#include "fsfuncs.h"
#include "funcs.h"
#include "migrate.h"

extern igame_settings *iGameSettings;

/* Both v2 files are needed, as the paths to scan are in repos.prefs */
static BOOL v2_files_exist(void)
{
	return check_path_exists((char *)DEFAULT_GAMESLIST_FILE) &&
	       check_path_exists((char *)DEFAULT_REPOS_FILE);
}

/* Check if collections.prefs already exists (v3) */
static BOOL v3_collections_exist(void)
{
	return check_path_exists((char *)DEFAULT_COLLECTIONS_FILE);
}

/* Copies the paths of repos.prefs as they are, like load_repos() reads them (up to the first empty line) */
static void copy_repos(collection *col)
{
	FILE *fp = fopen(DEFAULT_REPOS_FILE, "r");
	if (!fp)
		return;

	char line[MAX_PATH_SIZE];
	repos_list *last = NULL;

	while (fgets(line, sizeof(line), fp))
	{
		size_t len = strlen(line);
		while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
			line[--len] = '\0';
		if (len == 0)
			break;

		repos_list *repo = (repos_list *)calloc(1, sizeof(repos_list));
		if (!repo)
			break;

		strncpy(repo->repo, line, sizeof(repo->repo) - 1);

		if (last)
			last->next = repo;
		else
			col->scan_paths = repo;
		last = repo;
	}

	fclose(fp);
}

/*
 * Converts the iGame 2.x gameslist.csv and repos.prefs to the collection "Gameslist".
 * gameslist.csv is not touched, as the canonical name of the collection is its filename.
 */
void migrate_v2_to_v3(void)
{
	/* Already migrated or v2 files don't exist */
	if (v3_collections_exist() || !v2_files_exist())
		return;

	collection *col = (collection *)calloc(1, sizeof(collection));
	if (!col)
		return;

	strcpy(col->name, MIGRATED_COLLECTION_NAME);
	canonicalize_collection_name(col->name, col->filename_prefix, sizeof(col->filename_prefix));
	copy_repos(col);

	initCollectionsRegistry();
	addCollectionToRegistry(col);
	save_collections_prefs();
	cleanupCollectionsRegistry();  /* app_start() loads the file again */

	/* Make it the collection that iGame loads on start */
	strcpy(iGameSettings->default_collection, MIGRATED_COLLECTION_NAME);
	settings_write();
}
