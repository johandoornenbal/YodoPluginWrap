local root = arg[1] or "."
local action = root .. "/scripts/Yodo Replace Wrapper with VST3.lua"
local wrapper = {guid = "wrapper", name = "YODO Plugin Wrap", enabled = true}
local replacement = {guid = "replacement", name = "VST3: Fixture (Example)", enabled = true}
local cid = string.rep("A", 32)
local path = os.tmpname()
local file = assert(io.open(path, "wb"))
file:write("VST3", string.char(1, 0, 0, 0), cid)
file:close()

local function run(load_succeeds, identifier, input, rejected)
    local chain = {{guid = "before"}, wrapper, {guid = "after"}}
    local track = {}
    local undo = 0
    local messages = {}
    local prompted = false
    wrapper.enabled = true
    reaper = {
        GetTouchedOrFocusedFX = function() return true, 0, -1, 0, 1 end,
        GetTrack = function() return track end,
        TrackFX_GetNamedConfigParm = function(_, i)
            return true, chain[i + 1].name
        end,
        TrackFX_GetFXGUID = function(_, i) return chain[i + 1].guid end,
        GetUserFileNameForRead = function() return true, path end,
        EnumInstalledFX = function(i)
            if i == 0 then return true, replacement.name, identifier end
            return false
        end,
        GetUserInputs = function()
            prompted = true
            return input ~= nil, input
        end,
        GetTrackName = function() return true, "Track 1" end,
        ValidatePtr2 = function() return true end,
        ShowMessageBox = function(text, _, mode)
            messages[#messages + 1] = text
            return mode == 4 and 6 or 0
        end,
        TrackFX_GetEnabled = function(_, i) return chain[i + 1].enabled end,
        TrackFX_GetParamFromIdent = function() return 1 end,
        TrackFX_GetParamNormalized = function() return 0.75 end,
        TrackFX_GetPinMappings = function() return 1, 0 end,
        TrackFX_SetPinMappings = function() return true end,
        TrackFX_SetParamNormalized = function(_, i, _, wet) chain[i + 1].wet = wet end,
        TrackFX_AddByName = function(_, name, _, position)
            assert(name == replacement.name and position == -1001)
            table.insert(chain, 2, replacement)
            return 1
        end,
        TrackFX_SetEnabled = function(_, i, enabled) chain[i + 1].enabled = enabled end,
        TrackFX_SetPreset = function(_, i, preset)
            assert(i == 1 and preset == path and chain[3] == wrapper and not replacement.enabled)
            return load_succeeds
        end,
        TrackFX_Delete = function(_, i) return table.remove(chain, i + 1) ~= nil end,
        TrackFX_Show = function() end,
        Undo_BeginBlock2 = function() undo = undo + 1 end,
        Undo_EndBlock2 = function() undo = undo - 1 end,
    }
    dofile(action)
    assert(#chain == 3 and chain[1].guid == "before" and chain[3].guid == "after" and undo == 0)
    assert(prompted == (identifier == "Fixture.vst3"))
    if rejected then
        assert(chain[2] == wrapper and wrapper.enabled)
    elseif load_succeeds then
        assert(chain[2] == replacement and replacement.enabled and replacement.wet == 0.75)
    else
        assert(chain[2] == wrapper and wrapper.enabled and messages[#messages]:find("wrapper was kept"))
    end
end

local ok, failure = pcall(function()
    run(true, "Fixture.vst3<123{" .. cid .. "}")
    run(true, "Fixture.vst3:" .. "aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa")
    run(true, "Fixture.vst3", "Fixture")
    run(false, "Fixture.vst3", "VST3: Fixture (Example)")
    run(false, "Fixture.vst3", "Wrong effect", true)
    run(false, "Fixture.vst3", nil, true)
end)
os.remove(path)
assert(ok, failure)
