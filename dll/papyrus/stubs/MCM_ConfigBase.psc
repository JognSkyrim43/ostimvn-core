ScriptName MCM_ConfigBase extends Quest
{COMPILE-ONLY STUB (MCM Helper), written from the papyrus-reference corpus signatures. Never shipped: in game the real
MCM_ConfigBase comes from MCM Helper (MCMHelper.bsa).}
Event OnConfigInit()
EndEvent
Event OnConfigOpen()
EndEvent
Event OnConfigClose()
EndEvent
Event OnPageSelect(string a_page)
EndEvent
Event OnSettingChange(string a_ID)
EndEvent
Event OnGameReload()
EndEvent
int Function GetModSettingInt(string a_settingName) native
bool Function GetModSettingBool(string a_settingName) native
string Function GetModSettingString(string a_settingName) native
Function SetModSettingInt(string a_settingName, int a_value) native
Function SetModSettingBool(string a_settingName, bool a_value) native
Function SetModSettingString(string a_settingName, string a_value) native
Function RefreshMenu() native
