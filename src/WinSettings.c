/*
  WinSettings.c
  Settings window for iGame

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
#include <SDI_hook.h>

#define iGame_NUMBERS
#include "iGame_strings.h"

#include "iGameExtern.h"
#include "iGameGUI.h"
#include "funcs.h"
#include "strfuncs.h"
#include "WinSettings.h"

extern BOOL blockGuiGfx;

/* A checkbox with its label on the right, aligned to the left */
static APTR checkbox_row(APTR checkbox, ULONG label)
{
	return HGroup,
		Child, checkbox,
		Child, LLabel(GetMBString(label)),
		Child, HSpace(0),
		End;
}

/* Settings window: the sections are listed on the left and their options are shown on the right */
APTR getSettingsWindow(struct ObjApp *object)
{
	APTR LA_Width, LA_Height;
	APTR GR_Sections, GR_Buttons;

	object->CY_ScreenshotSizeContent[0] = (CONST_STRPTR)GetMBString(MSG_CY_ScreenshotSize0);
	object->CY_ScreenshotSizeContent[1] = (CONST_STRPTR)GetMBString(MSG_CY_ScreenshotSize1);
	object->CY_ScreenshotSizeContent[2] = (CONST_STRPTR)GetMBString(MSG_CY_ScreenshotSize2);
	object->CY_ScreenshotSizeContent[3] = NULL;

	object->RA_TitlesFromContent[0] = (CONST_STRPTR)GetMBString(MSG_RA_TitlesFrom0);
	object->RA_TitlesFromContent[1] = (CONST_STRPTR)GetMBString(MSG_RA_TitlesFrom1);
	object->RA_TitlesFromContent[2] = NULL;

	/* Titles */
	object->RA_TitlesFrom = RadioObject,
		MUIA_HelpNode, "RA_TitlesFrom",
		MUIA_Radio_Entries, object->RA_TitlesFromContent,
		End;

	object->CH_SmartSpaces = CheckMark(FALSE);
	object->CH_UseIgameDataTitle = CheckMark(FALSE);

	/* Screenshots */
	object->CH_Screenshots = CheckMark(FALSE);

	object->CH_NoGuiGfx = CheckMark(FALSE);
	if (blockGuiGfx)
	{
		set(object->CH_NoGuiGfx, MUIA_Disabled, TRUE);
	}

	object->CY_ScreenshotSize = CycleObject,
		MUIA_HelpNode, "CY_ScreenshotSize",
		MUIA_Frame, MUIV_Frame_Button,
		MUIA_Cycle_Entries, object->CY_ScreenshotSizeContent,
		End;

	object->GR_ScreenshotSize = HGroup,
		MUIA_HelpNode, "GR_ScreenshotSize",
		MUIA_Group_HorizSpacing, 5,
		MUIA_Group_VertSpacing, 5,
		Child, LLabel(GetMBString(MSG_LA_ScreenshotSize)),
		Child, HSpace(1),
		Child, object->CY_ScreenshotSize,
		End;

	LA_Width = TextObject,
		MUIA_Text_PreParse, "\033r",
		MUIA_Text_Contents, GetMBString(MSG_LA_Width),
		MUIA_Disabled, FALSE,
		MUIA_InnerLeft, 0,
		MUIA_InnerRight, 0,
		End;

	object->STR_Width = StringObject,
		MUIA_Disabled, TRUE,
		MUIA_Frame, MUIV_Frame_String,
		MUIA_HelpNode, "STR_Width",
		MUIA_String_Accept, "-0123456789",
		End;

	LA_Height = TextObject,
		MUIA_Text_PreParse, "\033r",
		MUIA_Text_Contents, GetMBString(MSG_LA_Height),
		MUIA_Disabled, FALSE,
		MUIA_InnerLeft, 0,
		MUIA_InnerRight, 0,
		End;

	object->STR_Height = StringObject,
		MUIA_Disabled, TRUE,
		MUIA_Frame, MUIV_Frame_String,
		MUIA_HelpNode, "STR_Height",
		MUIA_String_Accept, "-0123456789",
		End;

	object->GR_CustomSize = HGroup,
		MUIA_HelpNode, "GR_CustomSize",
		MUIA_Group_HorizSpacing, 5,
		MUIA_Group_VertSpacing, 5,
		Child, LA_Width,
		Child, object->STR_Width,
		Child, LA_Height,
		Child, object->STR_Height,
		End;

	/* Miscellaneous */
	object->CH_SaveStatsOnExit = CheckMark(FALSE);
	object->CH_FilterUseEnter = CheckMark(FALSE);
	object->CH_HideSidepanel = CheckMark(FALSE);
	object->CH_StartWithFavorites = CheckMark(FALSE);

	/* The options of each section, the extra space keeps them at the top */
	object->GR_SettingsPages = PageGroup,
		MUIA_HelpNode, "GR_SettingsPages",
		Child, VGroup,
			Child, VGroup,
				MUIA_Frame, MUIV_Frame_Group,
				MUIA_FrameTitle, GetMBString(MSG_RA_TitlesFromTitle),
				Child, HGroup,
					Child, object->RA_TitlesFrom,
					Child, HSpace(0),
					End,
				End,
			Child, checkbox_row(object->CH_SmartSpaces, MSG_LA_SmartSpaces),
			Child, checkbox_row(object->CH_UseIgameDataTitle, MSG_LA_UseIgameDataTitle),
			Child, VSpace(0),
		End,
		Child, VGroup,
			Child, checkbox_row(object->CH_Screenshots, MSG_LA_HideScreenshots),
			Child, checkbox_row(object->CH_NoGuiGfx, MSG_LA_NoGuiGfx),
			Child, object->GR_ScreenshotSize,
			Child, object->GR_CustomSize,
			Child, VSpace(0),
		End,
		Child, VGroup,
			Child, checkbox_row(object->CH_SaveStatsOnExit, MSG_LA_SaveStatsOnExit),
			Child, checkbox_row(object->CH_FilterUseEnter, MSG_LA_FilterUseEnter),
			Child, checkbox_row(object->CH_HideSidepanel, MSG_LA_HideSidepanel),
			Child, checkbox_row(object->CH_StartWithFavorites, MSG_LA_StartWithFavorites),
			Child, VSpace(0),
		End,
		End;

	/* The sections, in the same order as the pages */
	object->LV_SettingsSections = ListObject,
		InputListFrame,
		MUIA_List_AdjustWidth, TRUE,
		End;

	DoMethod(object->LV_SettingsSections, MUIM_List_InsertSingle, GetMBString(MSG_GR_TitlesTitle), MUIV_List_Insert_Bottom);
	DoMethod(object->LV_SettingsSections, MUIM_List_InsertSingle, GetMBString(MSG_GR_ScreenshotsTitle), MUIV_List_Insert_Bottom);
	DoMethod(object->LV_SettingsSections, MUIM_List_InsertSingle, GetMBString(MSG_GR_MiscTitle), MUIV_List_Insert_Bottom);
	set(object->LV_SettingsSections, MUIA_List_Active, 0);

	GR_Sections = ListviewObject,
		MUIA_Listview_List, object->LV_SettingsSections,
		MUIA_Listview_MultiSelect, MUIV_Listview_MultiSelect_None,
		End;

	object->BT_SettingsSave = SimpleButton(GetMBString(MSG_BT_SettingsSave));
	object->BT_SettingsUse = SimpleButton(GetMBString(MSG_BT_SettingsUse));
	object->BT_SettingsCancel = SimpleButton(GetMBString(MSG_BT_SettingsCancel));

	GR_Buttons = HGroup,
		MUIA_HelpNode, "GR_SettingsButtons",
		MUIA_Group_HorizSpacing, 5,
		MUIA_Group_VertSpacing, 5,
		Child, object->BT_SettingsSave,
		Child, VSpace(1),
		Child, object->BT_SettingsUse,
		Child, VSpace(1),
		Child, object->BT_SettingsCancel,
		End;

	return WindowObject,
		MUIA_Window_Title, GetMBString(MSG_WI_Settings),
		MUIA_Window_ID, MAKE_ID('5', 'I', 'G', 'A'),
		WindowContents, VGroup,
			MUIA_Group_HorizSpacing, 5,
			MUIA_Group_VertSpacing, 5,
			Child, HGroup,
				Child, GR_Sections,
				Child, object->GR_SettingsPages,
				End,
			Child, MUI_MakeObject(MUIO_HBar, 4),
			Child, GR_Buttons,
			End,
		End;
}

void setSettingsWindowMethods(struct ObjApp *object)
{
	MakeStaticHook(SettingFilterUseEnterChangedHook, setting_filter_use_enter_changed);
	MakeStaticHook(SettingSaveStatsOnExitChangedHook, setting_save_stats_on_exit_changed);
	MakeStaticHook(SettingSmartSpacesChangedHook, setting_smart_spaces_changed);
	MakeStaticHook(SettingTitlesFromChangedHook, setting_titles_from_changed);
	MakeStaticHook(SettingHideScreenshotChangedHook, setting_hide_screenshot_changed);
	MakeStaticHook(SettingNoGuiGfxChangedHook, setting_no_guigfx_changed);
	MakeStaticHook(SettingScreenshotSizeChangedHook, setting_screenshot_size_changed);
	MakeStaticHook(SettingsSaveHook, settings_save);
	MakeStaticHook(SettingHideSidePanelChangedHook, setting_hide_side_panel_changed);
	MakeStaticHook(SettingStartWithFavoritesChangedHook, setting_start_with_favorites_changed);
	MakeStaticHook(SettingsUseHook, settings_use);
	MakeStaticHook(SettingUseIgameDataTitleHook, settingUseIgameDataTitleChanged);

	DoMethod(object->WI_Settings,
		MUIM_Notify, MUIA_Window_CloseRequest, TRUE,
		object->WI_Settings,
		3,
		MUIM_Set, MUIA_Window_Open, FALSE
	);

	/* Show the options of the selected section */
	DoMethod(object->LV_SettingsSections,
		MUIM_Notify, MUIA_List_Active, MUIV_EveryTime,
		object->GR_SettingsPages,
		3,
		MUIM_Set, MUIA_Group_ActivePage, MUIV_TriggerValue
	);

	DoMethod(object->CH_Screenshots,
		MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
		object->App,
		2,
		MUIM_CallHook, &SettingHideScreenshotChangedHook
	);

	DoMethod(object->CH_Screenshots,
		MUIM_Notify, MUIA_Selected, TRUE,
		object->GR_ScreenshotSize,
		3,
		MUIM_Set, MUIA_Disabled, TRUE
	);

	DoMethod(object->CH_Screenshots,
		MUIM_Notify, MUIA_Selected, FALSE,
		object->GR_ScreenshotSize,
		3,
		MUIM_Set, MUIA_Disabled, FALSE
	);

	DoMethod(object->CH_Screenshots,
		MUIM_Notify, MUIA_Selected, FALSE,
		object->GR_CustomSize,
		3,
		MUIM_Set, MUIA_Disabled, FALSE
	);

	DoMethod(object->CH_NoGuiGfx,
		MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
		object->App,
		2,
		MUIM_CallHook, &SettingNoGuiGfxChangedHook
	);

	DoMethod(object->CY_ScreenshotSize,
		MUIM_Notify, MUIA_Cycle_Active, MUIV_EveryTime,
		object->App,
		2,
		MUIM_CallHook, &SettingScreenshotSizeChangedHook
	);

	DoMethod(object->RA_TitlesFrom,
		MUIM_Notify, MUIA_Radio_Active, MUIV_EveryTime,
		object->App,
		2,
		MUIM_CallHook, &SettingTitlesFromChangedHook
	);

	DoMethod(object->CH_SmartSpaces,
		MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
		object->App,
		2,
		MUIM_CallHook, &SettingSmartSpacesChangedHook
	);

	DoMethod(object->CH_UseIgameDataTitle,
		MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
		object->App,
		2,
		MUIM_CallHook, &SettingUseIgameDataTitleHook
	);

	DoMethod(object->CH_SaveStatsOnExit,
		MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
		object->App,
		2,
		MUIM_CallHook, &SettingSaveStatsOnExitChangedHook
	);

	DoMethod(object->CH_FilterUseEnter,
		MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
		object->App,
		2,
		MUIM_CallHook, &SettingFilterUseEnterChangedHook
	);

	DoMethod(object->CH_HideSidepanel,
		MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
		object->App,
		2,
		MUIM_CallHook, &SettingHideSidePanelChangedHook
	);

	DoMethod(object->CH_StartWithFavorites,
		MUIM_Notify, MUIA_Selected, MUIV_EveryTime,
		object->App,
		2,
		MUIM_CallHook, &SettingStartWithFavoritesChangedHook
	);

	DoMethod(object->BT_SettingsSave,
		MUIM_Notify, MUIA_Pressed, FALSE,
		object->App,
		2,
		MUIM_CallHook, &SettingsSaveHook
	);

	DoMethod(object->BT_SettingsSave,
		MUIM_Notify, MUIA_Pressed, FALSE,
		object->WI_Settings,
		3,
		MUIM_Set, MUIA_Window_Open, FALSE
	);

	DoMethod(object->BT_SettingsUse,
		MUIM_Notify, MUIA_Pressed, FALSE,
		object->App,
		2,
		MUIM_CallHook, &SettingsUseHook
	);

	DoMethod(object->BT_SettingsCancel,
		MUIM_Notify, MUIA_Pressed, FALSE,
		object->WI_Settings,
		3,
		MUIM_Set, MUIA_Window_Open, FALSE
	);

	DoMethod(object->WI_Settings,
		MUIM_Window_SetCycleChain, object->LV_SettingsSections,
		object->CH_Screenshots,
		object->CH_NoGuiGfx,
		object->CY_ScreenshotSize,
		object->STR_Width,
		object->STR_Height,
		object->RA_TitlesFrom,
		object->CH_SmartSpaces,
		object->CH_UseIgameDataTitle,
		object->CH_SaveStatsOnExit,
		object->CH_FilterUseEnter,
		object->CH_HideSidepanel,
		object->CH_StartWithFavorites,
		object->BT_SettingsSave,
		object->BT_SettingsUse,
		object->BT_SettingsCancel,
		0
	);
}
