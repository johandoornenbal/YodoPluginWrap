local r = reaper
local title = "YODO Wrap FX In Place"
local section = "YodoPluginWrap.WrapInPlace"
local max_token = 1048575

local function message(text)
    r.ShowMessageBox(text, title, 0)
end

local project = r.EnumProjects(-1, "")
if r.GetPlayStateEx(project) ~= 0 then return message("Stop playback and recording before wrapping an FX.") end

local track, fx
if r.GetTouchedOrFocusedFX then
    local ok, track_index, item, _, slot = r.GetTouchedOrFocusedFX(1)
    if ok and item == -1 then
        track = track_index == -1 and r.GetMasterTrack(project) or r.GetTrack(project, track_index)
        fx = slot
    end
end
if not track then
    local ok, values = r.GetUserInputs(title, 2, "Track number (0 for master),FX slot (1 is first)", "0,1")
    if not ok then return end
    local track_index, slot = values:match("^%s*(%d+)%s*,%s*(%d+)%s*$")
    if not track_index then return message("Enter a track number and a one-based FX slot.") end
    track_index, fx = tonumber(track_index), tonumber(slot) - 1
    track = track_index == 0 and r.GetMasterTrack(project) or r.GetTrack(project, track_index - 1)
end
if not track or fx < 0 or fx >= r.TrackFX_GetCount(track) then
    return message("Choose a top-level FX in the main chain of a track or the master.")
end

local _, name = r.TrackFX_GetFXName(track, fx, "")
local _, format = r.TrackFX_GetNamedConfigParm(track, fx, "fx_type")
local _, instrument = r.TrackFX_GetNamedConfigParm(track, fx, "is_instrument")
local supported = format == "VST3" or format == "AU" or name:match("^VST3:") or name:match("^AU:")
if not supported or instrument == "1" or name:find("YODO Plugin Wrap", 1, true) or r.TrackFX_GetOffline(track, fx) then
    return message("Choose an online stereo VST3 or Audio Unit effect.")
end
for param = 0, r.TrackFX_GetNumParams(track, fx) - 1 do
    local _, mod = r.TrackFX_GetNamedConfigParm(track, fx, "param." .. param .. ".mod.active")
    if r.GetFXEnvelope(track, fx, param, false) or mod == "1" then
        return message("This FX has parameter automation or modulation. Choose an FX with static settings.")
    end
end

local io_type, inputs, outputs = r.TrackFX_GetIOSize(track, fx)
if io_type < 0 or inputs < 2 or outputs < 2 then
    return message("The effect must expose stereo input and output pins.")
end
local pins, sidechain_pins = {}, { {0, 2, 0, 0}, {0, 3, 0, 0} }
local sidechain = false
local channels = r.GetMediaTrackInfo_Value(track, "I_NCHAN")
local lo_mask = (1 << math.min(32, channels)) - 1
local hi_mask = (1 << math.max(0, math.min(32, channels - 32))) - 1
for direction = 0, 1 do
    local count = direction == 0 and inputs or outputs
    for pin = 0, count - 1 do
        local low, high = r.TrackFX_GetPinMappings(track, fx, direction, pin)
        local mapped = (low & lo_mask) ~= 0 or (high & hi_mask) ~= 0
        if pin < 2 then
            pins[#pins + 1] = { direction, pin, low, high }
        elseif direction == 0 and pin < 4 then
            sidechain_pins[pin - 1] = { direction, pin, low, high }
            sidechain = sidechain or mapped
        elseif mapped then
            return message("This FX uses audio pins beyond one stereo sidechain.")
        end
    end
end
if sidechain then
    for _, pin in ipairs(sidechain_pins) do pins[#pins + 1] = pin end
end

local _, track_name = r.GetTrackName(track)
if r.ShowMessageBox(("Wrap %s on %s, FX slot %d?"):format(name, track_name, fx + 1), title, 4) ~= 6 then return end
local source_guid = r.TrackFX_GetFXGUID(track, fx)
local ok, chunk = r.GetTrackStateChunk(track, "", false)
if not source_guid or not ok then return message("Could not read the selected effect's state.") end

local request = os.tmpname()
local file = io.open(request, "wb")
if not file then return message("Could not create a temporary state file.") end
local written = file:write(source_guid, "\n", sidechain and "stereo-sidechain\n" or "", chunk)
local closed = file:close()
if not written or not closed then
    os.remove(request)
    return message("Could not save the selected effect's state.")
end
local token
repeat
    token = math.random(1, max_token)
until not r.HasExtState(section, tostring(token))
local key, result_key = tostring(token), "result" .. token
local wrapper_guid
local finalized = false
local enabled = r.TrackFX_GetEnabled(track, fx)
local wet_param = r.TrackFX_GetParamFromIdent(track, fx, ":wet")
local wet = wet_param >= 0 and r.TrackFX_GetParamNormalized(track, fx, wet_param) or nil

local function slot_for(guid)
    if not guid or not r.ValidatePtr2(project, track, "MediaTrack*") then return end
    for slot = 0, r.TrackFX_GetCount(track) - 1 do
        if r.TrackFX_GetFXGUID(track, slot) == guid then return slot end
    end
end

local function finish(success, error_message)
    if finalized then return end
    finalized = true
    r.DeleteExtState(section, key, false)
    r.DeleteExtState(section, result_key, false)
    os.remove(request)
    if not success then
        local wrapper = slot_for(wrapper_guid)
        if wrapper then r.TrackFX_Delete(track, wrapper) end
    end
    r.Undo_EndBlock2(project, success and "YODO wrap FX in place" or "YODO cancel wrap FX", 2)
    if error_message then message(error_message) end
end

r.Undo_BeginBlock2(project)
r.atexit(function() finish(false) end)
local wrapper = r.TrackFX_AddByName(track, "VST3: YODO Plugin Wrap", false, -1000 - fx)
if wrapper < 0 then return finish(false, "Install the YODO Plugin Wrap VST3 and rescan plugins.") end
wrapper_guid = r.TrackFX_GetFXGUID(track, wrapper)
r.TrackFX_SetEnabled(track, wrapper, false)
if sidechain then
    local _, wrapper_inputs = r.TrackFX_GetIOSize(track, wrapper)
    if wrapper_inputs < 4 then
        return finish(false, "Install the wrapper update with stereo sidechain inputs.")
    end
end
local parameter
for index = 0, r.TrackFX_GetNumParams(track, wrapper) - 1 do
    local _, param_name = r.TrackFX_GetParamName(track, wrapper, index, "")
    if param_name == "YODO Wrap Request" then parameter = index; break end
end
if not parameter then return finish(false, "Update YODO Plugin Wrap to the version that supports this action.") end
r.SetExtState(section, key, request, false)
if not r.TrackFX_SetParamNormalized(track, wrapper, parameter, token / max_token) then
    return finish(false, "Could not send the import request to the wrapper.")
end
local deadline = r.time_precise() + 30
local function poll()
    local current_wrapper, source = slot_for(wrapper_guid), slot_for(source_guid)
    if not current_wrapper or not source or current_wrapper + 1 ~= source or current_wrapper ~= fx
        or r.EnumProjects(-1, "") ~= project or r.GetPlayStateEx(project) ~= 0 then
        return finish(false, "The project or FX chain changed. Run the action again.")
    end
    local result = r.GetExtState(section, result_key)
    if result ~= "" then
        if result ~= "ok" then return finish(false, result) end
        for _, pin in ipairs(pins) do
            if not r.TrackFX_SetPinMappings(track, current_wrapper, table.unpack(pin)) then
                return finish(false, "Could not preserve the source FX pin routing.")
            end
        end
        if wet then
            local param = r.TrackFX_GetParamFromIdent(track, current_wrapper, ":wet")
            if param < 0 or not r.TrackFX_SetParamNormalized(track, current_wrapper, param, wet) then
                return finish(false, "Could not preserve the source FX wet mix.")
            end
        end
        if not r.TrackFX_Delete(track, source) then return finish(false, "Could not remove the original FX.") end
        r.TrackFX_SetEnabled(track, current_wrapper, enabled)
        finish(true)
        r.TrackFX_Show(track, current_wrapper, 3)
    elseif r.time_precise() >= deadline then
        finish(false, "Timed out waiting for the wrapper. The original effect is still on the track.")
    else
        r.defer(poll)
    end
end
r.defer(poll)
