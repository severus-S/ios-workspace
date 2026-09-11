-- 本地读音匹配：全拼、首字母简拼、zh/ch/sh 简拼及混合输入。
local M = {}

local function forms(reading)
  local result, seen = {}, {}
  local function add(value)
    if value ~= "" and not seen[value] then result[#result + 1] = value; seen[value] = true end
  end
  add(reading)
  if reading:match("^[nl]ve$") then add(reading:gsub("ve$", "ue")) end
  if reading:match("^[nl]ue$") then add(reading:gsub("ue$", "ve")) end
  if reading:match("^[jqxy]u") then add(reading:gsub("u", "v", 1)) end
  if reading:match("^[jqxy]v") then add(reading:gsub("v", "u", 1)) end
  if reading:match("^[zcs]h") then add(reading:sub(1, 2)) end
  add(reading:sub(1, 1))
  return result
end

local function exact(input, readings)
  local memo = {}
  local function visit(index, position)
    if position > #input then return index > #readings and 1 or 2 end
    if index > #readings then return 0 end
    if input:sub(position, position) == "'" then
      if index == 1 or input:sub(position + 1, position + 1) == "'" then return 0 end
      position = position + 1
      if position > #input then return 2 end
    end
    local key = index .. ":" .. position
    if memo[key] then return memo[key] end
    local remaining = input:sub(position)
    local completion = 0
    for _, code in ipairs(readings[index]) do
      if remaining:sub(1, #code) == code then
        local found = visit(index + 1, position + #code)
        if found == 1 then memo[key] = 1; return 1 end
        if found == 2 then completion = 2 end
      elseif #remaining < #code and code:sub(1, #remaining) == remaining then
        completion = 2
      end
    end
    memo[key] = completion
    return completion
  end
  return visit(1, 1)
end

function M.match(text, input, reverse, allow_correction)
  if input == "" or input:find("[^a-z']") then return false, false, false, "unsupported_input" end
  local count = utf8.len(text)
  if not count or count < 1 or count > 32 then return false, false, false, "invalid_text_length" end
  local readings = {}
  for _, codepoint in utf8.codes(text) do
    local choices, seen = {}, {}
    for reading in reverse:lookup(utf8.char(codepoint)):gmatch("%S+") do
      if reading:match("^[a-z]+$") then
        for _, code in ipairs(forms(reading)) do
          if not seen[code] then choices[#choices + 1] = code; seen[code] = true end
        end
      end
    end
    if #choices == 0 then return false, false, false, "reading_not_found" end
    readings[#readings + 1] = choices
  end
  local matched = exact(input, readings)
  if matched > 0 then return true, matched == 2, false, "" end
  -- 轻微纠错只尝试一次相邻字母对调，短输入不纠错，分隔符也不交换。
  if allow_correction and #input >= 4 and #input <= 128 then
    for position = 1, #input - 1 do
      local first, second = input:sub(position, position), input:sub(position + 1, position + 1)
      if first ~= second and first ~= "'" and second ~= "'" then
        local changed = input:sub(1, position - 1) .. second .. first .. input:sub(position + 2)
        matched = exact(changed, readings)
        if matched > 0 then return true, matched == 2, true, "" end
      end
    end
  end
  return false, false, false, "input_not_matched"
end

function M.match_code(code, input)
  local readings = {}
  for syllable in code:gmatch("%S+") do readings[#readings + 1] = forms(syllable) end
  return #readings > 0 and exact(input, readings) == 1
end

return M
