local root = arg[1] or "."
local action = root .. "/scripts/Yodo Replace Wrapper with VST3.lua"
local wrapper = {guid = "wrapper", name = "YODO Plugin Wrap", enabled = true}
local replacement = {guid = "replacement", name = "VST3: Fixture (Example)", enabled = true}
local cid = string.rep("A", 32)
local path = os.tmpname()
local file = assert(io.open(path, "wb"))
file:write("VST3", string.char(1, 0, 0, 0), cid)
file:close()

local direct_chain = ([=[BYPASS 0 0
<AU "AU: AULowpass (Apple)" "Apple: AULowpass" "" 1635083896 1819304307 1634758764
  6QMAAAAAAAACAAAAAQAAAAAAAAACAAAAAAAAAAIAAAABAAAAAAAAAAIAAAAAAAAA+QEAADw/eG1sIHZlcnNpb249IjEuMCIgZW5jb2Rpbmc9IlVURi04Ij8+CjwhRE9D
  VFlQRSBwbGlzdCBQVUJMSUMgIi0vL0FwcGxlLy9EVEQgUExJU1QgMS4wLy9FTiIgImh0dHA6Ly93d3cuYXBwbGUuY29tL0RURHMvUHJvcGVydHlMaXN0LTEuMC5kdGQi
  Pgo8cGxpc3QgdmVyc2lvbj0iMS4wIj4KPGRpY3Q+Cgk8a2V5PmRhdGE8L2tleT4KCTxkYXRhPgoJQUFBQUFBQUFBQUFBQUFBQ0FBQUFBRVhYb0FBQUFBQUJBQUFBQUE9
  PQoJPC9kYXRhPgoJPGtleT5tYW51ZmFjdHVyZXI8L2tleT4KCTxpbnRlZ2VyPjE2MzQ3NTg3NjQ8L2ludGVnZXI+Cgk8a2V5Pm5hbWU8L2tleT4KCTxzdHJpbmc+VW50
  aXRsZWQ8L3N0cmluZz4KCTxrZXk+c3VidHlwZTwva2V5PgoJPGludGVnZXI+MTgxOTMwNDMwNzwvaW50ZWdlcj4KCTxrZXk+dHlwZTwva2V5PgoJPGludGVnZXI+MTYz
  NTA4Mzg5NjwvaW50ZWdlcj4KCTxrZXk+dmVyc2lvbjwva2V5PgoJPGludGVnZXI+MDwvaW50ZWdlcj4KPC9kaWN0Pgo8L3BsaXN0PgoBAAAAAAAAAAAA
>
FXID {CF2ED463-F000-5A4E-8BEB-3034F8779928}
WAK 0 0
]=]):gsub("FXID [^\n]+", "FXID " .. replacement.guid)
local winning_au = [=[<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>data</key>
	<data>
	AAAAAAAAAAAAAAACAAAAAEQ00YEAAAABNgAAAA==
	</data>
	<key>manufacturer</key>
	<integer>1634758764</integer>
	<key>name</key>
	<string>Winning preset</string>
	<key>subtype</key>
	<integer>1819304307</integer>
	<key>type</key>
	<integer>1635083896</integer>
	<key>version</key>
	<integer>0</integer>
</dict>
</plist>
]=]

local reserialized = [=[  6QMAAAAAAAACAAAAAQAAAAAAAAACAAAAAAAAAAIAAAABAAAAAAAAAAIAAAAAAAAACAIAADw/eG1sIHZlcnNpb249IjEuMCIgZW5jb2Rpbmc9IlVURi04Ij8+CjwhRE9D
  VFlQRSBwbGlzdCBQVUJMSUMgIi0vL0FwcGxlLy9EVEQgUExJU1QgMS4wLy9FTiIgImh0dHA6Ly93d3cuYXBwbGUuY29tL0RURHMvUHJvcGVydHlMaXN0LTEuMC5kdGQi
  Pgo8cGxpc3QgdmVyc2lvbj0iMS4wIj4KPGRpY3Q+Cgk8a2V5PnZlcnNpb248L2tleT4KCTxpbnRlZ2VyPjA8L2ludGVnZXI+Cgk8a2V5PnR5cGU8L2tleT4KCTxpbnRl
  Z2VyPjE2MzUwODM4OTY8L2ludGVnZXI+Cgk8a2V5PnN1YnR5cGU8L2tleT4KCTxpbnRlZ2VyPjE4MTkzMDQzMDc8L2ludGVnZXI+Cgk8a2V5Pm5hbWU8L2tleT4KCTxz
  dHJpbmc+SG9zdCByZW5hbWVkIHRoZSBwcmVzZXQ8L3N0cmluZz4KCTxrZXk+bWFudWZhY3R1cmVyPC9rZXk+Cgk8aW50ZWdlcj4xNjM0NzU4NzY0PC9pbnRlZ2VyPgoJ
  PGtleT5kYXRhPC9rZXk+Cgk8ZGF0YT4KCUFBQUFBQUFBQUFBQUFBQUNBQUFBQUVRMDBZRUFBQUFCTmdBQUFBPT0KCTwvZGF0YT4KPC9kaWN0Pgo8L3BsaXN0PgoBAAAA
  AAAAAAAA
]=]

local expected_juce = "VkMyIRQAAAA8U0VUVElOR1MgZ2Fpbj0iMiIvPgA="
local juce_equivalent = [=[  6QMAAAAAAAACAAAAAQAAAAAAAAACAAAAAAAAAAIAAAABAAAAAAAAAAIAAAAAAAAAWgIAADw/eG1sIHZlcnNpb249IjEuMCIgZW5jb2Rpbmc9IlVURi04Ij8+CjwhRE9D
  VFlQRSBwbGlzdCBQVUJMSUMgIi0vL0FwcGxlLy9EVEQgUExJU1QgMS4wLy9FTiIgImh0dHA6Ly93d3cuYXBwbGUuY29tL0RURHMvUHJvcGVydHlMaXN0LTEuMC5kdGQi
  Pgo8cGxpc3QgdmVyc2lvbj0iMS4wIj4KPGRpY3Q+Cgk8a2V5PmRhdGE8L2tleT4KCTxkYXRhPgoJQUFBQUFBQUFBQUFBQUFBQ0FBQUFBRVEwMFlFQUFBQUJOZ0FBQUE9
  PQoJPC9kYXRhPgoJPGtleT5qdWNlUGx1Z2luU3RhdGU8L2tleT4KCTxkYXRhPgoJVmtNeUlSUUFBQUE4VTBWVVZFbE9SMU1nWjJGcGJqMGlNaUl2UGdBQUFBQUEKCTwv
  ZGF0YT4KCTxrZXk+bWFudWZhY3R1cmVyPC9rZXk+Cgk8aW50ZWdlcj4xNjM0NzU4NzY0PC9pbnRlZ2VyPgoJPGtleT5uYW1lPC9rZXk+Cgk8c3RyaW5nPldpbm5pbmcg
  cHJlc2V0PC9zdHJpbmc+Cgk8a2V5PnN1YnR5cGU8L2tleT4KCTxpbnRlZ2VyPjE4MTkzMDQzMDc8L2ludGVnZXI+Cgk8a2V5PnR5cGU8L2tleT4KCTxpbnRlZ2VyPjE2
  MzUwODM4OTY8L2ludGVnZXI+Cgk8a2V5PnZlcnNpb248L2tleT4KCTxpbnRlZ2VyPjA8L2ludGVnZXI+CjwvZGljdD4KPC9wbGlzdD4KAQAAAAAAAAAAAA==
]=]
local juce_changed = [=[  6QMAAAAAAAACAAAAAQAAAAAAAAACAAAAAAAAAAIAAAABAAAAAAAAAAIAAAAAAAAAWgIAADw/eG1sIHZlcnNpb249IjEuMCIgZW5jb2Rpbmc9IlVURi04Ij8+CjwhRE9D
  VFlQRSBwbGlzdCBQVUJMSUMgIi0vL0FwcGxlLy9EVEQgUExJU1QgMS4wLy9FTiIgImh0dHA6Ly93d3cuYXBwbGUuY29tL0RURHMvUHJvcGVydHlMaXN0LTEuMC5kdGQi
  Pgo8cGxpc3QgdmVyc2lvbj0iMS4wIj4KPGRpY3Q+Cgk8a2V5PmRhdGE8L2tleT4KCTxkYXRhPgoJQUFBQUFBQUFBQUFBQUFBQ0FBQUFBRVEwMFlFQUFBQUJOZ0FBQUE9
  PQoJPC9kYXRhPgoJPGtleT5qdWNlUGx1Z2luU3RhdGU8L2tleT4KCTxkYXRhPgoJVmtNeUlSUUFBQUE4VTBWVVZFbE9SMU1nWjJGcGJqMGlNeUl2UGdBQUFBQUEKCTwv
  ZGF0YT4KCTxrZXk+bWFudWZhY3R1cmVyPC9rZXk+Cgk8aW50ZWdlcj4xNjM0NzU4NzY0PC9pbnRlZ2VyPgoJPGtleT5uYW1lPC9rZXk+Cgk8c3RyaW5nPldpbm5pbmcg
  cHJlc2V0PC9zdHJpbmc+Cgk8a2V5PnN1YnR5cGU8L2tleT4KCTxpbnRlZ2VyPjE4MTkzMDQzMDc8L2ludGVnZXI+Cgk8a2V5PnR5cGU8L2tleT4KCTxpbnRlZ2VyPjE2
  MzUwODM4OTY8L2ludGVnZXI+Cgk8a2V5PnZlcnNpb248L2tleT4KCTxpbnRlZ2VyPjA8L2ludGVnZXI+CjwvZGljdD4KPC9wbGlzdD4KAQAAAAAAAAAAAA==
]=]

local function run(load_succeeds, identifier, input, rejected, au, from_button, chunk_result)
    local test_path = path
    local replacement_name = replacement.name
    if au then
        test_path = path .. ".aupreset"
        local preset = assert(io.open(test_path, "wb"))
        local xml = chunk_result == "mismatch" and winning_au:gsub("1634758764", "1634758765") or winning_au
        if chunk_result == "juce-equivalent" or chunk_result == "juce-changed" then
            xml = xml:gsub("</dict>", "<key>jucePluginState</key><data>" .. expected_juce .. "</data></dict>")
        end
        preset:write(xml)
        preset:close()
        replacement_name = "AU: Fixture (Example)"
    end
    local chain = {{guid = "before"}, wrapper, {guid = "after"}}
    local track = {}
    local undo = 0
    local messages = {}
    local prompted = false
    local written = false
    local au_chunk = "<TRACK\n<FXCHAIN\n" .. direct_chain .. "BYPASS 0 0\n<VST Wrapper\nwrapper-state\n>\n"
        .. "FXID " .. wrapper.guid .. "\nWAK 0 0\n>\n>\n"
    local original_chunk = au_chunk
    local fresh_guid = "{01234567-89AB-CDEF-0123-456789ABCDEF}"
    replacement.guid = "replacement"
    wrapper.enabled = true
    reaper = {
        GetTouchedOrFocusedFX = function() return true, 0, -1, 0, 1 end,
        GetTrack = function() return track end,
        TrackFX_GetNamedConfigParm = function(_, i)
            return true, chain[i + 1].name
        end,
        TrackFX_GetFXGUID = function(_, i) return chain[i + 1].guid end,
        TrackFX_GetCount = function() return #chain end,
        GetTrackStateChunk = function() return true, au_chunk end,
        genGuid = function() return fresh_guid end,
        SetTrackStateChunk = function(_, revised)
            assert(au and chunk_result ~= "mismatch")
            assert(revised ~= au_chunk and revised:find("wrapper-state", 1, true))
            local original_prefix = original_chunk:match("^(.-)\n  ")
            local original_suffix = original_chunk:match("(\n>\nFXID replacement.*)$")
            assert(revised:sub(1, #original_prefix) == original_prefix)
            local replacement_suffix = original_suffix:gsub("FXID replacement", "FXID " .. fresh_guid)
            assert(revised:sub(-#replacement_suffix) == replacement_suffix)
            written = true
            if chunk_result == "reject" then return false end
            assert(revised:find("FXID " .. fresh_guid, 1, true))
            replacement.guid = fresh_guid
            au_chunk = original_chunk:gsub("FXID replacement", "FXID " .. fresh_guid)
            if chunk_result == "accept" then au_chunk = revised end
            local readback = ({
                reserialized = reserialized,
                ["juce-equivalent"] = juce_equivalent,
                ["juce-changed"] = juce_changed,
            })[chunk_result]
            if readback then
                au_chunk = au_chunk:gsub("(<AU[^\n]*\n).-(\n>\n)", function(header, suffix)
                    return header .. readback:gsub("\n$", "") .. suffix
                end)
            end
            return true
        end,
        GetExtState = function(_, key)
            if from_button then return key == "preset" and test_path or "Fixture" end
            return ""
        end,
        DeleteExtState = function() end,
        GetUserFileNameForRead = function()
            assert(not from_button)
            return true, test_path
        end,
        EnumInstalledFX = function(i)
            if i == 0 then return true, replacement_name, identifier end
            return false
        end,
        GetUserInputs = function(_, _, caption)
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
            assert(name == replacement_name and position == -1001)
            table.insert(chain, 2, replacement)
            return 1
        end,
        TrackFX_SetEnabled = function(_, i, enabled) chain[i + 1].enabled = enabled end,
        TrackFX_SetPreset = function(_, i, preset)
            assert(i == 1 and chain[3] == wrapper and not replacement.enabled)
            assert(preset == test_path)
            return load_succeeds
        end,
        TrackFX_Delete = function(_, i) return table.remove(chain, i + 1) ~= nil end,
        TrackFX_Show = function() end,
        Undo_BeginBlock2 = function() undo = undo + 1 end,
        Undo_EndBlock2 = function() undo = undo - 1 end,
    }
    dofile(action)
    assert(#chain == 3 and chain[1].guid == "before" and chain[3].guid == "after" and undo == 0)
    assert(prompted == (not from_button and (identifier == "Fixture.vst3" or au == true)))
    assert(written == (au == true and not load_succeeds and chunk_result ~= "mismatch"))
    if rejected then
        assert(chain[2] == wrapper and wrapper.enabled)
    elseif load_succeeds or chunk_result == "accept" or chunk_result == "reserialized" or chunk_result == "juce-equivalent" then
        assert(chain[2] == replacement and replacement.enabled and replacement.wet == 0.75)
    else
        assert(chain[2] == wrapper and wrapper.enabled and messages[#messages]:lower():find("wrapper was kept"))
        if au then
            local reason = chunk_result == "reject" and "REAPER rejected the updated track state."
                or chunk_result == "mismatch" and "The exported preset belongs to a different AU component."
                or chunk_result == "juce-changed" and "Different preset fields: jucePluginState."
                or "The fresh AU returned its previous settings. Different preset fields: data."
            assert(messages[#messages]:find(reason, 1, true))
        end
    end
    if au then os.remove(test_path) end
end

local ok, failure = pcall(function()
    run(true, "Fixture.vst3<123{" .. cid .. "}")
    run(true, "Fixture.vst3:" .. "aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa")
    run(true, "Fixture.vst3", "Fixture")
    run(false, "Fixture.vst3", "VST3: Fixture (Example)")
    run(false, "Fixture.vst3", "Wrong effect", true)
    run(false, "Fixture.vst3", nil, true)
    run(true, "Fixture.vst3", nil, false, false, true)
    run(true, "Fixture.component", "AU: Fixture (Example)", false, true)
    run(false, "Fixture.component", nil, false, true, true)
    run(false, "Fixture.component", nil, false, true, true, "accept")
    run(false, "Fixture.component", nil, false, true, true, "reserialized")
    run(false, "Fixture.component", nil, false, true, true, "juce-equivalent")
    run(false, "Fixture.component", nil, false, true, true, "juce-changed")
    run(false, "Fixture.component", nil, false, true, true, "reject")
    run(false, "Fixture.component", nil, false, true, true, "mismatch")
end)
os.remove(path)
assert(ok, failure)


-- Exercise the isolated state comparator with synthetic Genesis values.
local action_file = assert(io.open(action, "rb"))
local source = action_file:read("*a")
action_file:close()
local compare_state = assert(load((source:gsub("replace_wrapper%(%)%s*$", "return same_juce_state"))))()
local function blob(value) return {tag = "data", value = value} end
local expected = blob([=[
QW5hbG9nWEdlbmVzaXMAAQRkc3AvZ3NfZHNwL3AxL25ldXJhbC9tb2RlbGZpbGVwYXRoAAEXBU1vZGVsIEZvbGRlci90ZXN0Lmdl
bgBkc3AvZ3NfZHNwL3AxL25ldXJhbC9sb2NhbFJvb3RQYXRoAAECBQBkc3AvZ3NfZHNwL3AxL25ldXJhbC91aV9zdGF0ZQABBQEA
AAAAZHNwL2dzX2RzcC9wMS9uZXVyYWwvdWlfbWVzc2FnZQABAgUAAQFQQVJBTQABAmlkAAEbBWRzcC9nc19kc3AvcDEvdGlsdGVx
L2ZyZXEAdmFsdWUAAQkEAAAA4AAAaUAA
]=])
assert(compare_state(expected, blob([=[
QW5hbG9nWEdlbmVzaXMAAQJkc3AvZ3NfZHNwL3AxL25ldXJhbC9tb2RlbGZpbGVwYXRoAAEXBU1vZGVsIEZvbGRlci90ZXN0Lmdl
bgBkc3AvZ3NfZHNwL3AxL25ldXJhbC9sb2NhbFJvb3RQYXRoAAEOBU1vZGVsIEZvbGRlcgABAVBBUkFNAAECaWQAARsFZHNwL2dz
X2RzcC9wMS90aWx0ZXEvZnJlcQB2YWx1ZQABCQQAAABAAABpQAA=
]=])))
assert(not compare_state(expected, blob([=[
QW5hbG9nWEdlbmVzaXMAAQJkc3AvZ3NfZHNwL3AxL25ldXJhbC9tb2RlbGZpbGVwYXRoAAEXBU1vZGVsIEZvbGRlci90ZXN0Lmdl
bgBkc3AvZ3NfZHNwL3AxL25ldXJhbC9sb2NhbFJvb3RQYXRoAAEOBU1vZGVsIEZvbGRlcgABAVBBUkFNAAECaWQAARsFZHNwL2dz
X2RzcC9wMS90aWx0ZXEvZnJlcQB2YWx1ZQABCQQAAAAAACBpQAA=
]=])))
assert(not compare_state(expected, blob([=[
QW5hbG9nWEdlbmVzaXMAAQJkc3AvZ3NfZHNwL3AxL25ldXJhbC9tb2RlbGZpbGVwYXRoAAEXBU90aGVyIEZvbGRlci90ZXN0Lmdl
bgBkc3AvZ3NfZHNwL3AxL25ldXJhbC9sb2NhbFJvb3RQYXRoAAEOBU1vZGVsIEZvbGRlcgABAVBBUkFNAAECaWQAARsFZHNwL2dz
X2RzcC9wMS90aWx0ZXEvZnJlcQB2YWx1ZQABCQQAAABAAABpQAA=
]=])))
