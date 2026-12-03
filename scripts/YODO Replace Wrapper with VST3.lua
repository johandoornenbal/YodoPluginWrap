local r = reaper
local action = "YODO Replace Wrapper with VST3"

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

local function installed_vst3(cid)
    local index = 0
    local found
    while true do
        local ok, name, ident = r.EnumInstalledFX(index)
        if not ok then break end
        if name:match("^VST3:%s*") and ident and ident:upper():find("{" .. cid .. "}", 1, true) then
            if found and found ~= name then return end
            found = name
        end
        index = index + 1
    end
    return found
end

local function replace_wrapper()
    local track, fx, wrapper_guid = focused_wrapper()
    if not wrapper_guid then
        return message("Focus YODO Plugin Wrap in the track or master FX chain and run the action again.")
    end

    local chosen, path = r.GetUserFileNameForRead("", "Choose the settings exported by YODO Plugin Wrap", ".vstpreset")
    if not chosen then return end
    local file = io.open(path, "rb")
    if not file then return message("REAPER could not read that preset.") end
    local header = file:read(40) or ""
    file:close()
    local cid = header:sub(9, 40):upper()
    if header:sub(1, 4) ~= "VST3" or #cid ~= 32 or cid:find("[^0-9A-F]") then
        return message("Choose a valid VST3 preset exported from the wrapper.")
    end

    local effect = installed_vst3(cid)
    if not effect then
        return message("No unique installed VST3 matched the preset. Check that REAPER has scanned the effect.")
    end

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

    r.Undo_BeginBlock2(0)
    local inserted = r.TrackFX_AddByName(track, effect, false, -1000 - fx)
    local ok = false
    if inserted >= 0 then
        r.TrackFX_SetEnabled(track, inserted, false)
        if inserted == fx and r.TrackFX_GetFXGUID(track, fx + 1) == wrapper_guid
            and r.TrackFX_SetPreset(track, inserted, path) then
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
        return message("REAPER could not complete the replacement. The wrapper was kept.")
    end
    r.TrackFX_Show(track, inserted, 3)
end

replace_wrapper()
