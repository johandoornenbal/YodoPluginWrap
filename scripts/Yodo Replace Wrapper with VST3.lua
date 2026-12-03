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

-- Core Foundation may write dictionary keys in another order on read-back.
-- Compare plist values while keeping array order and string contents intact.
local function parse_plist(xml)
    if not xml then return end
    local start = xml:find("<plist[%s>]")
    local open_end = start and xml:find(">", start, true)
    if not open_end then return end
    local pos = open_end + 1

    local function read_value(depth)
        if depth > 64 then return end
        local first, last, tag, empty = xml:find("^%s*<([a-z]+)%s*(/?)>", pos)
        if not first then return end
        pos = last + 1
        if tag == "dict" or tag == "array" then
            local value = {}
            if empty == "" then
                local close = "</" .. tag .. ">"
                while true do
                    local _, finish = xml:find("^%s*" .. close, pos)
                    if finish then pos = finish + 1; break end
                    local item = read_value(depth + 1)
                    if not item then return end
                    if tag == "array" then
                        value[#value + 1] = item
                    else
                        if item.tag ~= "key" or value[item.value] ~= nil then return end
                        local child = read_value(depth + 1)
                        if not child then return end
                        value[item.value] = child
                    end
                end
            end
            return {tag = tag, value = value}
        end

        local value = ""
        if empty == "" then
            local close_start, finish = xml:find("</" .. tag .. ">", pos, true)
            if not finish then return end
            value, pos = xml:sub(pos, close_start - 1), finish + 1
        end
        if tag == "data" then
            value = value:gsub("%s", "")
        elseif tag == "real" or tag == "integer" then
            value = tonumber(value)
            if not value then return end
        end
        return {tag = tag, value = value}
    end

    local root = read_value(0)
    if not root or root.tag ~= "dict" or not xml:find("^%s*</plist>%s*$", pos) then return end
    return root.value
end

local function plist_identity(plist)
    if not plist then return end
    local values = {}
    for _, key in ipairs({"type", "subtype", "manufacturer"}) do
        local item = plist[key]
        if not item or item.tag ~= "integer" then return end
        values[#values + 1] = tostring(item.value)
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
            local first, fxid, finish = line:match("^%s*FXID%s+()(%S+)()%s*$")
            if fxid and fxid:lower() == guid:lower() then
                local body = chunk:sub(block.first, block.last - 1)
                local data = decode64(body)
                if not data then return nil, "The stored AU block has invalid base64." end
                local xml_start = data:find("<?xml", 1, true)
                if not xml_start or xml_start <= 4 then return nil, "The stored AU block has no supported XML plist." end
                -- REAPER puts a little-endian plist byte count immediately
                -- before the plist. Preserve the routing and trailing fields.
                local length = string.unpack("<I4", data, xml_start - 4)
                local xml = data:sub(xml_start, xml_start + length - 1)
                local plist = parse_plist(xml)
                if #xml ~= length or plist_identity(plist) ~= block.identity then
                    return nil, "The stored AU plist length or component IDs did not match its header."
                end
                block.plist = plist
                block.guid_first, block.guid_end = pos + first - 1, pos + finish - 1
                block.indent = body:match("^[ \t]*")
                block.prefix, block.xml, block.suffix = data:sub(1, xml_start - 5), xml, data:sub(xml_start + length)
                return block
            end
            if fxid or line:match("^%s*[<>]") or line:match("^%s*BYPASS%s") then block = nil end
        end
    end
end

local function same_values(a, b)
    if type(a) ~= type(b) then return false end
    if type(a) ~= "table" then return a == b end
    for key, value in pairs(a) do
        if not same_values(value, b[key]) then return false end
    end
    for key in pairs(b) do
        if a[key] == nil then return false end
    end
    return true
end

local function juce_xml(item)
    if not item or item.tag ~= "data" then return end
    local bytes = decode64(item.value)
    if not bytes or #bytes < 8 or bytes:sub(1, 4) ~= "VC2!" then return end
    local length = string.unpack("<I4", bytes, 5)
    if length == 0 or length > #bytes - 8 then return end
    if bytes:sub(9 + length):find("[^%z]") then return end
    local xml = bytes:sub(9, 8 + length)
    -- Only pass standalone state documents to the XML canonicalizer.
    if xml:find("<!DOCTYPE", 1, true) or xml:find("<!ENTITY", 1, true) then return end
    return xml
end

local function canonical_xml(xml)
    local path = os.tmpname()
    local file = io.open(path, "wb")
    if not file then return end
    local written = file:write(xml)
    file:close()
    local result
    if written then
        local quoted = "'" .. path:gsub("'", "'\\''") .. "'"
        local called, process = pcall(io.popen, "/usr/bin/xmllint --nonet --c14n " .. quoted .. " 2>/dev/null", "r")
        if called and process then
            local output = process:read("*a")
            if process:close() and output ~= "" then result = output end
        end
    end
    os.remove(path)
    return result
end

-- JUCE ValueTree::writeToStream uses NUL-terminated identifiers and
-- compressed lengths. Keep variant payloads intact unless a specific
-- comparison below knows their type and meaning.
local function read_value_tree(data)
    local pos = 1

    local function count()
        local width = data:byte(pos)
        if not width or width > 4 or pos + width > #data then return end
        local value = 0
        for offset = 1, width do value = value | (data:byte(pos + offset) << (8 * (offset - 1))) end
        pos = pos + width + 1
        return value
    end

    local function identifier()
        local finish = data:find("\0", pos, true)
        if not finish or finish == pos then return end
        local value = data:sub(pos, finish - 1)
        pos = finish + 1
        return value
    end

    local function node(depth)
        if depth > 64 then return end
        local kind = identifier()
        local properties = kind and count()
        if not properties or properties > #data - pos + 1 then return end
        local values = {}
        for _ = 1, properties do
            local key = identifier()
            local size = key and count()
            if not size or values[key] or size > #data - pos + 1 then return end
            values[key] = data:sub(pos, pos + size - 1)
            pos = pos + size
        end
        local children = count()
        if not children or children > #data - pos + 1 then return end
        local result = {kind = kind, values = values, children = {}}
        for i = 1, children do
            result.children[i] = node(depth + 1)
            if not result.children[i] then return end
        end
        return result
    end

    local tree = node(0)
    if pos == #data + 1 then return tree end
end

local function variant_string(value)
    if value then return value:match("^\5([^%z]*)%z$") end
end

-- Genesis drops empty UI properties and derives a folder label from the model path.
local function genesis_metadata_matches(key, expected, actual)
    local prefix, field = key:match("^(dsp/gs_dsp/p%d+/neural/)([^/]+)$")
    if not prefix then return false end
    local a, b = expected[key], actual[key]
    if field == "ui_state" then
        local zero = "\1\0\0\0\0"
        return (a == nil or a == zero) and (b == nil or b == zero)
    end
    if field == "ui_message" then
        return (a == nil or variant_string(a) == "") and (b == nil or variant_string(b) == "")
    end
    if field == "localRootPath" and variant_string(a) == "" then
        local model = expected[prefix .. "modelfilepath"]
        local path = model == actual[prefix .. "modelfilepath"] and variant_string(model)
        local folder = path and path:match("([^/]+)/[^/]+$")
        return folder ~= nil and variant_string(b) == folder
    end
    return false
end

local function same_tree(a, b, genesis)
    if a.kind ~= b.kind or #a.children ~= #b.children then return false end

    local function match(key)
        local x, y = a.values[key], b.values[key]
        if x == y then return true end
        if a.kind == "AnalogXGenesis" then return genesis_metadata_matches(key, a.values, b.values) end
        local id = genesis and a.kind == "PARAM" and key == "value" and variant_string(a.values.id)
        if id and id:match("^dsp/gs_dsp/p%d+/tilteq/freq$") and a.values.id == b.values.id and x and y
            and #x == 9 and #y == 9 and x:byte(1) == 4 and y:byte(1) == 4 then
            local p, q = string.unpack("<d", x, 2), string.unpack("<d", y, 2)
            return math.abs(p - q) <= math.min(0.001, 0.000001 * math.max(1, math.abs(p), math.abs(q)))
        end
        return false
    end

    for key in pairs(a.values) do if not match(key) then return false end end
    for key in pairs(b.values) do if not match(key) then return false end end
    for i, child in ipairs(a.children) do
        if not same_tree(child, b.children[i], genesis) then return false end
    end
    return true
end

local function same_juce_state(expected, actual)
    if same_values(expected, actual) then return true end
    local a, b = juce_xml(expected), juce_xml(actual)
    if a and b then
        if a == b then return true end
        local canonical = canonical_xml(a)
        return canonical ~= nil and canonical == canonical_xml(b)
    end
    if not expected or not actual or expected.tag ~= "data" or actual.tag ~= "data" then return false end
    local expected_bytes, actual_bytes = decode64(expected.value), decode64(actual.value)
    if not expected_bytes or not actual_bytes then return false end
    local expected_tree, actual_tree = read_value_tree(expected_bytes), read_value_tree(actual_bytes)
    return expected_tree ~= nil and actual_tree ~= nil and same_tree(expected_tree, actual_tree, expected_tree.kind == "AnalogXGenesis")
end

local function same_au_state(expected, actual)
    for key, value in pairs(expected) do
        if key == "jucePluginState" then
            if not same_juce_state(value, actual[key]) then return false end
        elseif not same_values(value, actual[key]) then
            return false
        end
    end
    for key in pairs(actual) do
        if expected[key] == nil then return false end
    end
    return true
end

local function save_au_comparison(expected, actual, guid)
    if not r.GetResourcePath then return end
    local path = r.GetResourcePath() .. "/YodoPluginWrap-AU-" .. guid:sub(2, -2) .. ".txt"
    local file = io.open(path, "wb")
    if not file then return end
    local written = file:write("Exported AU preset:\n", expected, "\nREAPER AU read-back:\n", actual)
    local closed = file:close()
    if written and closed then return path end
end

local function load_au_state(track, guid, fresh_guid, path)
    local xml = preset_xml(path)
    if not xml then return false, "The exported AU preset could not be read or converted to XML." end
    local plist = parse_plist(xml)
    local identity = plist_identity(plist)
    if not identity then return false, "The exported AU preset did not contain valid component IDs." end

    local ok, chunk = r.GetTrackStateChunk(track, "", false)
    if not ok then return false, "REAPER did not return the track state before the transfer." end
    local block, reason = read_au_block(chunk, guid)
    if not block then return false, reason or "The new AU could not be found in the track state." end
    if block.identity ~= identity then return false, "The exported preset belongs to a different AU component." end

    local payload = block.prefix .. string.pack("<I4", #xml) .. xml .. block.suffix
    local revised = chunk:sub(1, block.first - 1) .. encode64(payload, block.indent, block.newline)
                 .. chunk:sub(block.last, block.guid_first - 1) .. fresh_guid .. chunk:sub(block.guid_end)
    -- REAPER may reuse a live AU when the FXID is unchanged. The effect we
    -- just added is disposable; give it a fresh identity so the AU opens
    -- with the supplied state instead of keeping its existing settings.
    if not r.SetTrackStateChunk(track, revised, false) then
        return false, "REAPER rejected the updated track state."
    end

    local read_ok, saved = r.GetTrackStateChunk(track, "", false)
    if not read_ok then return false, "REAPER did not return the track state after the transfer." end
    local loaded, read_reason = read_au_block(saved, fresh_guid)
    if not loaded then return false, read_reason or "The new AU could not be found after updating the track state." end

    -- The host can rename the current preset without changing its saved settings.
    plist.name, loaded.plist.name = nil, nil
    if not same_au_state(plist, loaded.plist) then
        block.plist.name = nil
        local details = same_values(block.plist, loaded.plist)
            and "The fresh AU returned its previous settings."
            or "The fresh AU returned different settings."
        local keys = {}
        for key in pairs(plist) do
            local equal = key == "jucePluginState" and same_juce_state(plist[key], loaded.plist[key])
                          or same_values(plist[key], loaded.plist[key])
            if not equal then keys[#keys + 1] = key end
        end
        for key in pairs(loaded.plist) do
            if plist[key] == nil then keys[#keys + 1] = key end
        end
        table.sort(keys)
        local diagnostic = save_au_comparison(xml, loaded.xml, fresh_guid)
        local suffix = diagnostic and "\n\nPreset comparison saved to:\n" .. diagnostic or ""
        return false, details .. " Different preset fields: " .. table.concat(keys, ", ") .. "." .. suffix
    end
    return true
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

    local au_failure = "REAPER did not insert the replacement in the expected FX slot."
    local fresh_guid
    local function load_preset(index)
        if r.TrackFX_SetPreset(track, index, path) then return true end
        if format ~= "AU" then return false end

        local guid = r.TrackFX_GetFXGUID(track, index)
        if not guid or guid == "" then return false end
        local candidate = r.genGuid()
        if not candidate or #candidate ~= 38 or not candidate:match("^%{[%x%-]+%}$")
            or candidate:lower() == guid:lower() then
            au_failure = "REAPER did not generate a fresh FX identity for the AU."
            return false
        end
        fresh_guid = candidate
        local called, loaded, reason = pcall(load_au_state, track, guid, fresh_guid, path)
        au_failure = called and reason or "The AU state transfer reported a script error."
        if loaded and called then au_failure = "REAPER changed the FX chain during the transfer." end
        return called and loaded
    end

    r.Undo_BeginBlock2(0)
    local inserted = r.TrackFX_AddByName(track, effect, false, -1000 - fx)
    local ok = false
    if inserted >= 0 then
        local inserted_guid = r.TrackFX_GetFXGUID(track, inserted)
        r.TrackFX_SetEnabled(track, inserted, false)
        if inserted == fx and r.TrackFX_GetFXGUID(track, fx + 1) == wrapper_guid
            and load_preset(inserted)
            and r.TrackFX_GetFXGUID(track, inserted) == (fresh_guid or inserted_guid)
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
            for index = r.TrackFX_GetCount(track) - 1, 0, -1 do
                local guid = r.TrackFX_GetFXGUID(track, index)
                if guid == inserted_guid or (fresh_guid and guid == fresh_guid) then
                    r.TrackFX_Delete(track, index)
                end
            end
        end
    end
    r.Undo_EndBlock2(0, action, -1)

    if not ok then
        if format == "AU" then
            return message("The AU replacement did not complete. The wrapper was kept.\n\n" .. au_failure)
        end
        return message("REAPER could not complete the replacement. The wrapper was kept.")
    end
    r.TrackFX_Show(track, inserted, 3)
end

replace_wrapper()
