ScriptName OStimVN_MCM extends MCM_ConfigBase
{OStim VN's MCM page (MCM Helper). Quest OSV_MCMQuest in OStimVN.esp; its player alias carries SKI_PlayerLoadGameAlias
so OnGameReload runs on every load.
MCM Helper keeps the values (MCM\Config\OStimVN\settings.ini defaults, MCM\Settings\OStimVN.ini the player's values).
OStimVN.dll reads the same files (SKSE\Plugins\OStimVN.ini first, the MCM's on top) and is the one that acts on them:
this script only tells it when a value changed, and fills the read-only info lines.}

Event OnConfigInit()
	OStimVN.SettingsChanged()
	FillInfo()
EndEvent

Event OnGameReload()
	parent.OnGameReload()
	OStimVN.SettingsChanged()
	FillInfo()
EndEvent

Event OnConfigOpen()
	FillInfo()
EndEvent

Event OnPageSelect(string a_page)
	FillInfo()
	RefreshMenu()
EndEvent

Event OnSettingChange(string a_ID)
	; the type is the id's first letter (MCM Helper's naming): b toggle, i number / menu / key, s text
	string t = StringUtil.GetNthChar(a_ID, 0)
	if t == "b"
		if GetModSettingBool(a_ID)
			OStimVN.MCMSet(a_ID, "1")
		else
			OStimVN.MCMSet(a_ID, "0")
		endif
	elseif t == "i"
		OStimVN.MCMSet(a_ID, "" + GetModSettingInt(a_ID))
	elseif t == "s"
		OStimVN.MCMSet(a_ID, GetModSettingString(a_ID))
	endif
EndEvent

; the read-only lines on the "Stories" and "Developer" pages
Function FillInfo()
	SetModSettingString("sStoriesInfo:Stories", OStimVN.StoriesInfo())
	string missing = OStimVN.MissingAnimations()
	if missing == ""
		missing = "None detected"
	endif
	SetModSettingString("sMissingAnimations:Stories", missing)
	string playing = OStimVN.PlayingStory()
	if playing == ""
		playing = "None"
	endif
	SetModSettingString("sPlaying:Stories", playing)
	string url = OStimVN.CharactersUrl()
	if url == ""
		url = "Off (web port 0)"
	endif
	SetModSettingString("sCharactersUrl:Developer", url)
	SetModSettingString("sVersion:Developer", OStimVN.GetVersion())
EndFunction

; "Reload stories" (config.json action CallFunction)
Function ReloadStoriesAction()
	if OStimVN.ReloadStories()
		Debug.Notification("OStim VN: reading the story packs again.")
	endif
	Utility.WaitMenuMode(1.0)
	FillInfo()
	RefreshMenu()
EndFunction
