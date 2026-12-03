local r = reaper
local action = "Yodo Replace Wrapped Effect"
local handoff = "YodoPluginWrap.Replace"

local function message(text)
    r.ShowMessageBox(text, action, 0)
end

local function focused_wrapper()
    local ok, track_index, item_index, _, fx = r.GetTouchedOrFocusedFX(1)
    if not ok or item_index ~= -1 or fx < 0 or fx >= 0x1000000 then return end
    local track = track_index == -1 and r.GetMasterTrack(0) or r.GetTrack(0, track_index)
    if not track then return end
    local named, name = r.TrackFX_GetNamedConfigParm(track, fx, "fx_name")
    if not named then return end
    name = name:gsub("^VST3:%s*", "")
    if name ~= "YODO Plugin Wrap" and name ~= "YODO Plugin Wrap (Doornenbal Audio)" then return end
    local guid = r.TrackFX_GetFXGUID(track, fx)
    if guid and guid ~= "" then return track, fx, guid end
end

local function effect_name(name)
    return name:gsub("^VST3:%s*", ""):gsub("^AU:%s*", ""):match("^%s*(.-)%s*$"):lower()
end

local function identifier_matches(ident, cid)
    -- REAPER identifiers can include a class ID with or without braces or dashes.
    for token in (ident or ""):upper():gmatch("[%x%-]+") do
        if token:gsub("-", "") == cid then return true end
    end
    return false
end

local function installed_effect(format, cid, suggested)
    local index = 0
    local installed, matching = {}, {}
    while true do
        local ok, name, ident = r.EnumInstalledFX(index)
        if not ok then break end
        local label = effect_name(name)
        if name:match("^" .. format .. ":%s*") and label ~= "yodo plugin wrap"
            and label ~= "yodo plugin wrap (doornenbal audio)" then
            installed[#installed + 1] = {name = name, label = label}
            if cid and identifier_matches(ident, cid) then matching[#matching + 1] = name end
        end
        index = index + 1
    end
    if #matching == 1 then return matching[1] end

    local function named(input)
        local requested = effect_name(input)
        local full_matches, short_matches = {}, {}
        for _, effect in ipairs(installed) do
            if effect.label == requested then
                full_matches[#full_matches + 1] = effect.name
            elseif effect.label:gsub(" %([^()]*%)$", "") == requested then
                short_matches[#short_matches + 1] = effect.name
            end
        end
        local candidates = #full_matches > 0 and full_matches or short_matches
        if #candidates == 1 then return candidates[1] end
    end

    local found = suggested ~= "" and named(suggested)
    if found then return found end

    local accepted, input = r.GetUserInputs(action, 1, "Exact name from REAPER's " .. format .. " list:", suggested)
    if not accepted then return end
    found = named(input)
    if found then return found end
    message("No unique installed " .. format .. " matches that name. Use the full name from REAPER's FX browser.")
end

local function replace_wrapper()
    local track, fx, wrapper_guid = focused_wrapper()
    if not wrapper_guid then
        return message("Focus YODO Plugin Wrap in the track or master FX chain and run the action again.")
    end

    local path, suggested = r.GetExtState(handoff, "preset"), r.GetExtState(handoff, "effect")
    if path ~= "" then
        r.DeleteExtState(handoff, "preset", false)
        r.DeleteExtState(handoff, "effect", false)
    else
        local chosen
        chosen, path = r.GetUserFileNameForRead("", "Choose a .vstpreset or .aupreset exported by YODO Plugin Wrap", "")
        if not chosen then return end
    end

    local file = io.open(path, "rb")
    if not file then return message("REAPER could not read that preset.") end
    local header = file:read(512) or ""
    file:close()

    local format, cid
    if path:lower():match("%.aupreset$") and (header:sub(1, 8) == "bplist00" or header:find("<plist", 1, true)) then
        format = "AU"
    else
        cid = header:sub(9, 40):upper()
        if header:sub(1, 4) ~= "VST3" or #cid ~= 32 or cid:find("[^0-9A-F]") then
            return message("Choose a valid VST3 or AU preset exported from the wrapper.")
        end
        format = "VST3"
    end

    local filename = path:match("[^/\\]+$") or path
    if suggested == "" then suggested = filename:gsub("%.[^.]+$", "") end
    local effect = installed_effect(format, cid, suggested)
    if not effect then return end

    local _, track_name = r.GetTrackName(track)
    local confirmation = ("Replace YODO Plugin Wrap on %s with %s and load the chosen preset?"):format(track_name, effect)
    if r.ShowMessageBox(confirmation, action, 4) ~= 6 then return end
    if not r.ValidatePtr2(0, track, "MediaTrack*") or r.TrackFX_GetFXGUID(track, fx) ~= wrapper_guid then
        return message("The FX chain changed. Refocus the wrapper and run the action again.")
    end

    local enabled = r.TrackFX_GetEnabled(track, fx)
    local wet_param = r.TrackFX_GetParamFromIdent(track, fx, ":wet")
    local wet = wet_param >= 0 and r.TrackFX_GetParamNormalized(track, fx, wet_param)
    local pins = {}
    for output = 0, 1 do
        for pin = 0, 1 do
            local low, high = r.TrackFX_GetPinMappings(track, fx, output, pin)
            pins[#pins + 1] = {output, pin, low, high}
        end
    end

    local function load_preset(index)
        if r.TrackFX_SetPreset(track, index, path) then return true end
        if format ~= "AU" then return false end

        local accepted, preset_name = r.GetUserInputs(action, 1,
            "REAPER rejected this AU file. Name of preset already imported in REAPER:", "")
        return accepted and preset_name:match("%S") and r.TrackFX_SetPreset(track, index, preset_name)
    end

    r.Undo_BeginBlock2(0)
    local inserted = r.TrackFX_AddByName(track, effect, false, -1000 - fx)
    local ok = false
    if inserted >= 0 then
        r.TrackFX_SetEnabled(track, inserted, false)
        if inserted == fx and r.TrackFX_GetFXGUID(track, fx + 1) == wrapper_guid
            and load_preset(inserted)
            and r.TrackFX_GetFXGUID(track, fx + 1) == wrapper_guid then
            for _, pin in ipairs(pins) do
                r.TrackFX_SetPinMappings(track, inserted, table.unpack(pin))
            end
            local replacement_wet = r.TrackFX_GetParamFromIdent(track, inserted, ":wet")
            if wet and replacement_wet >= 0 then
                r.TrackFX_SetParamNormalized(track, inserted, replacement_wet, wet)
            end
            ok = r.TrackFX_Delete(track, fx + 1)
            if ok then r.TrackFX_SetEnabled(track, inserted, enabled) end
        end
        if not ok then r.TrackFX_Delete(track, inserted) end
    end
    r.Undo_EndBlock2(0, action, -1)

    if not ok then
        if format == "AU" then
            return message("REAPER could not apply the AU preset to the native effect. The wrapper was kept. "
                .. "You can export the .aupreset from the wrapper for use with a compatible Audio Unit preset importer.")
        end
        return message("REAPER could not complete the replacement. The wrapper was kept.")
    end
    r.TrackFX_Show(track, inserted, 3)
end

replace_wrapper()
