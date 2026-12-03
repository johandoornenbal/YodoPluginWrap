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

local alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"
local digits = {}
for i = 1, #alphabet do digits[alphabet:sub(i, i)] = i - 1 end

local function decode64(text)
    text = text:gsub("%s", "")
    if #text % 4 ~= 0 or text:find("[^%w+/=]") then return end
    local output = {}
    for i = 1, #text, 4 do
        local a, b, c, d = text:sub(i, i + 3):match("(.)(.)(.)(.)")
        if not (digits[a] and digits[b]) or (c == "=" and d ~= "=")
            or ((c == "=" or d == "=") and i + 3 ~= #text)
            or (c ~= "=" and not digits[c]) or (d ~= "=" and not digits[d]) then return end
        local bits = (digits[a] << 18) | (digits[b] << 12) | ((digits[c] or 0) << 6) | (digits[d] or 0)
        output[#output + 1] = string.char(bits >> 16)
        if c ~= "=" then output[#output + 1] = string.char((bits >> 8) & 255) end
        if d ~= "=" then output[#output + 1] = string.char(bits & 255) end
    end
    return table.concat(output)
end

local function encode64(data, indent, newline)
    local output = {}
    for position = 1, #data, 3 do
        local a, b, c = data:byte(position, position + 2)
        local bits = (a << 16) | ((b or 0) << 8) | (c or 0)
        local function digit(shift)
            local index = ((bits >> shift) & 63) + 1
            return alphabet:sub(index, index)
        end
        output[#output + 1] = digit(18) .. digit(12) .. (b and digit(6) or "=") .. (c and digit(0) or "=")
    end
    local encoded = table.concat(output)
    local lines = {}
    for i = 1, #encoded, 128 do
        lines[#lines + 1] = indent .. encoded:sub(i, i + 127) .. newline
    end
    return table.concat(lines)
end

local function preset_xml(path)
    local file = io.open(path, "rb")
    if not file then return end
    local data = file:read("*a")
    file:close()
    if not data or data:sub(1, 8) ~= "bplist00" then return data end

    -- Native macOS tool, used for binary AU presets exported by the wrapper.
    local quoted = "'" .. path:gsub("'", "'\\''") .. "'"
    local process = io.popen("/usr/bin/plutil -convert xml1 -o - -- " .. quoted .. " 2>/dev/null", "r")
    if not process then return end
    data = process:read("*a")
    if process:close() then return data end
end

local function plist_identity(xml)
    if not xml or not xml:match("^<%?xml") or not xml:match("</plist>%s*$") then return end
    local values = {}
    for _, key in ipairs({"type", "subtype", "manufacturer"}) do
        local value = tonumber(xml:match("<key>" .. key .. "</key>%s*<integer>(%d+)</integer>"))
        if not value then return end
        values[#values + 1] = tostring(value)
    end
    return table.concat(values, " ")
end

local function read_au_block(chunk, guid)
    local block
    for pos, line in chunk:gmatch("()([^\n]*\n)") do
        if line:match("^%s*<AU%s") then
            local type_id, subtype, maker = line:match(" (%d+) (%d+) (%d+)%s*$")
            block = type_id and {
                first = pos + #line, identity = table.concat({type_id, subtype, maker}, " "),
                indent = "  ", newline = line:match("\r?\n$")
            }
        elseif block and not block.last and line:match("^%s*>%s*$") then
            block.last = pos
        elseif block and block.last then
            local fxid = line:match("^%s*FXID%s+(%S+)%s*$")
            if fxid == guid then
                local body = chunk:sub(block.first, block.last - 1)
                local data = decode64(body)
                if not data then return end
                local xml_start = data:find("<?xml", 1, true)
                if not xml_start or xml_start <= 4 then return end
                -- REAPER puts a little-endian plist byte count immediately
                -- before the plist. Preserve the routing and trailing fields.
                local length = string.unpack("<I4", data, xml_start - 4)
                local xml = data:sub(xml_start, xml_start + length - 1)
                if #xml ~= length or plist_identity(xml) ~= block.identity then return end
                block.indent = body:match("^[ \t]*")
                block.prefix, block.xml, block.suffix = data:sub(1, xml_start - 5), xml, data:sub(xml_start + length)
                return block
            end
            if fxid or line:match("^%s*[<>]") or line:match("^%s*BYPASS%s") then block = nil end
        end
    end
end

local function same_plist(a, b)
    local function normalise(xml)
        return xml:gsub("\r\n", "\n"):gsub(">%s+<", "><"):gsub("<data>(.-)</data>", function(data)
            return "<data>" .. data:gsub("%s", "") .. "</data>"
        end):gsub("%s+$", "")
    end
    return normalise(a) == normalise(b)
end

local function load_au_state(track, guid, path)
    local xml = preset_xml(path)
    local identity = plist_identity(xml)
    if not identity then return false end

    local ok, chunk = r.GetTrackStateChunk(track, "", false)
    local block = ok and read_au_block(chunk, guid)
    if not block or block.identity ~= identity then return false end

    local payload = block.prefix .. string.pack("<I4", #xml) .. xml .. block.suffix
    local revised = chunk:sub(1, block.first - 1) .. encode64(payload, block.indent, block.newline)
                 .. chunk:sub(block.last)
    if not r.SetTrackStateChunk(track, revised, false) then return false end

    local read_ok, saved = r.GetTrackStateChunk(track, "", false)
    local loaded = read_ok and read_au_block(saved, guid)
    return loaded and same_plist(xml, loaded.xml)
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

        local guid = r.TrackFX_GetFXGUID(track, index)
        return guid and guid ~= "" and load_au_state(track, guid, path)
    end

    r.Undo_BeginBlock2(0)
    local inserted = r.TrackFX_AddByName(track, effect, false, -1000 - fx)
    local ok = false
    if inserted >= 0 then
        local inserted_guid = r.TrackFX_GetFXGUID(track, inserted)
        r.TrackFX_SetEnabled(track, inserted, false)
        if inserted == fx and r.TrackFX_GetFXGUID(track, fx + 1) == wrapper_guid
            and load_preset(inserted)
            and r.TrackFX_GetFXGUID(track, inserted) == inserted_guid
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
        if not ok and inserted_guid and inserted_guid ~= "" then
            for index = 0, r.TrackFX_GetCount(track) - 1 do
                if r.TrackFX_GetFXGUID(track, index) == inserted_guid then
                    r.TrackFX_Delete(track, index)
                    break
                end
            end
        end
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
