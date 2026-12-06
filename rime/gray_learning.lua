-- 个人词优先；新学习按上屏事件保存，删除或改写时撤销对应的一次学习。
local M = { translator = {}, processor = {} }
local spelling = require("gray_spelling")
local database, counts, personal, personal_rows = nil, {}, {}, {}
local fixed = {}
local codes, adjustments, generations = {}, {}, {}
local learned_rows, revision = {}, 0

local function valid_text(text)
  local length = utf8.len(text)
  return length and length > 0 and length <= 128 and not text:find("[%z\1-\31]")
end

local function event(value)
  local active, generation, text = value:match("^([01])\t(%d+)\t(.*)$")
  if active then return active, tonumber(generation), text end
  active, text = value:match("^([01])\t(.*)$")
  return active, 0, text
end

local function add_code(text, code)
  codes[text] = codes[text] or {}
  codes[text][code] = true
end

local function frequency(text)
  return math.max(0, (counts[text] or 0) + (adjustments[text] or 0))
end

local function ensure()
  if database then return end
  local db = LevelDb("gray_learning")
  assert(db and db:open(), "gray_learning_open_failed")
  for key, value in db:query("word/"):iter() do
    local generation, adjustment = value:match("^(%d+)\t(-?%d+)$")
    local text = key:sub(6)
    if generation and valid_text(text) then
      generations[text], adjustments[text] = tonumber(generation), tonumber(adjustment)
    end
  end
  for _, value in db:query("event/"):iter() do
    local active, generation, text = event(value)
    if active == "1" and valid_text(text) and generation == (generations[text] or 0) then counts[text] = (counts[text] or 0) + 1 end
  end
  local file = io.open(rime_api.get_user_data_dir() .. "/gray_user_words.dict.yaml", "r")
  if file then
    local body = false
    for line in file:lines() do
      if line == "..." then body = true
      elseif body then
        local text, code = line:match("^([^\t]+)\t([a-z ]+)")
        if text and valid_text(text) then
          personal[text] = true
          add_code(text, code)
          local first = code:sub(1, 1)
          personal_rows[first] = personal_rows[first] or {}
          personal_rows[first][#personal_rows[first] + 1] = {text = text, code = code}
        end
      end
    end
    file:close()
  end
  for _, name in ipairs({"gray_user_phrases.txt", "custom_phrase.txt"}) do
    local phrases = io.open(rime_api.get_user_data_dir() .. "/" .. name, "r")
    if phrases then
      for line in phrases:lines() do
        local text, code = line:match("^([^#][^\t]*)\t([^\t]+)")
        if text and valid_text(text) then fixed[text] = true; add_code(text, code) end
      end
      phrases:close()
    end
  end
  database = db
end

function M.apply(action, token, text)
  ensure()
  if action == "undo_many" then
    local any = false
    for id in token:gmatch("[^,]+") do
      any = true
      if not M.apply("undo", id, "") then return false end
    end
    return any
  end
  if not token:match("^[%w%-]+$") or #token > 128 then return false end
  local key = "event/" .. token
  local previous = database:fetch(key)
  if action == "commit" then
    if previous then return true end
    if not valid_text(text) or not database:update(key, "1\t" .. (generations[text] or 0) .. "\t" .. text) then return false end
    counts[text] = (counts[text] or 0) + 1
  elseif action == "undo" then
    if not previous then return database:update(key, "0\t") end
    local active, generation, word = event(previous)
    if active ~= "1" then return true end
    if not database:update(key, "0\t") then return false end
    if generation == (generations[word] or 0) then counts[word] = math.max(0, (counts[word] or 0) - 1) end
  else return false end
  learned_rows = {}; revision = revision + 1
  return true
end

function M.count(text) ensure(); return counts[text] or 0 end
function M.is_fixed(text) ensure(); return fixed[text] == true end

local function quote(value)
  return '"' .. value:gsub('[%z\1-\31\\"]', function(char)
    if char == '\\' then return '\\\\' end
    if char == '"' then return '\\"' end
    return string.format('\\u%04x', char:byte())
  end) .. '"'
end

function M.manage(command, reverse)
  ensure()
  local action, argument, text = command:match("^([^\t]+)\t([^\t]+)\t(.*)$")
  if not action or text:find("[%z\1-\31]") or #text > 512 then return '{"status":"error","error":"invalid_word_request"}' end
  if action == "query" then
    local offset = tonumber(argument)
    if not offset or offset < 0 or offset % 1 ~= 0 then return '{"status":"error","error":"invalid_word_offset"}' end
    local all, rows = {}, {}
    for word in pairs(personal) do all[word] = true end
    for word in pairs(fixed) do all[word] = true end
    for word, count in pairs(counts) do if count > 0 then all[word] = true end end
    for word, adjustment in pairs(adjustments) do if adjustment ~= 0 then all[word] = true end end
    local query, compact = text:lower(), text:lower():gsub("[%s']", "")
    for word in pairs(all) do
      local matched = word:lower():find(query, 1, true) ~= nil
      if not matched and compact ~= "" then
        for code in pairs(codes[word] or {}) do
          local normalized = code:lower():gsub("[%s']", "")
          if normalized:find(compact, 1, true) or spelling.match_code(code, compact) then matched = true; break end
        end
        if not matched and not codes[word] and compact:match("^[a-z]+$") then matched = spelling.match(word, compact, reverse, false) end
      end
      if matched then rows[#rows + 1] = word end
    end
    table.sort(rows, function(a, b)
      if (a == text) ~= (b == text) then return a == text end
      if frequency(a) ~= frequency(b) then return frequency(a) > frequency(b) end
      if (counts[a] or 0) ~= (counts[b] or 0) then return (counts[a] or 0) > (counts[b] or 0) end
      return a < b
    end)
    if offset >= #rows then offset = math.max(0, math.floor((#rows - 1) / 50) * 50) end
    local output, bytes = {}, 0
    for index = offset + 1, math.min(#rows, offset + 50) do
      local word = rows[index]
      local spellings = {}; for code in pairs(codes[word] or {}) do spellings[#spellings + 1] = code end; table.sort(spellings)
      local source = {}
      if personal[word] then source[#source + 1] = "个人导入" end
      if fixed[word] then source[#source + 1] = "自定义短语" end
      if (counts[word] or 0) > 0 then source[#source + 1] = "本机学习" end
      if #source == 0 then source[1] = "手动调整" end
      local row = string.format('{"text":%s,"code":%s,"source":%s,"frequency":%d,"uses":%d,"adjustment":%d}',
        quote(word), quote(table.concat(spellings, " / ")), quote(table.concat(source, "、")), frequency(word), counts[word] or 0, adjustments[word] or 0)
      -- 分页响应控制在管道正文容量内，编码较多的条目也不会截断 JSON。
      if bytes + #row > 24000 then break end
      bytes = bytes + #row; output[#output + 1] = row
    end
    return string.format('{"status":"ok","total":%d,"offset":%d,"rows":[%s]}', #rows, offset, table.concat(output, ","))
  end
  if not valid_text(text) or not (personal[text] or fixed[text] or (counts[text] or 0) > 0 or (adjustments[text] or 0) ~= 0) then
    return '{"status":"error","error":"word_not_found"}'
  end
  local generation, adjustment = generations[text] or 0, adjustments[text] or 0
  if action == "weight" then
    local target = tonumber(argument)
    if not target or target < 0 or target > 1000000000 or target % 1 ~= 0 then return '{"status":"error","error":"invalid_word_frequency"}' end
    adjustment = target - (counts[text] or 0)
  elseif action == "reset" then adjustment = 0
  elseif action == "clear" then generation, adjustment = generation + 1, 0
  else return '{"status":"error","error":"unknown_word_action"}' end
  -- 一次原子写入切换词的学习代次，旧事件的迟到撤销不会影响后续的新学习。
  if not database:update("word/" .. text, generation .. "\t" .. adjustment) then return '{"status":"error","error":"word_save_failed"}' end
  generations[text], adjustments[text] = generation, adjustment
  if action == "clear" then counts[text] = 0 end
  learned_rows = {}; revision = revision + 1
  return '{"status":"ok"}'
end

function M.translator.init(env)
  ensure()
  env.native = Component.ScriptTranslator(env.engine, "translator", "script_translator")
  -- 原有 Rime 学习库继续参与查询；新的计数由确认上屏后的可撤销记录负责。
  env.native:set_memorize_callback(function(translator, entry)
    -- 尚未重开的旧客户端没有文本回执，继续沿用其原来的学习方式。
    if env.engine.context:get_property("gray_learning_supported") ~= "1" then return translator:memorize(entry) end
    return false
  end)
end
function M.translator.func(input, segment, env)
  local translation = env.native:query(input, segment)
  if translation then for candidate in translation:iter() do yield(candidate) end end
end
function M.translator.fini(env) env.native:disconnect(); env.native = nil end

function M.processor.init(env)
  ensure()
  env.reverse = ReverseDb("build/gray_readings.reverse.bin")
  env.connection = env.engine.context.property_update_notifier:connect(function(context, name)
    if name == "gray_word_command" then
      local ok, result = pcall(M.manage, context:get_property(name), env.reverse)
      context:set_property("gray_word_result", ok and result or '{"status":"error","error":"word_operation_failed"}')
      return
    end
    if name ~= "gray_learning_command" then return end
    local action, token, text = context:get_property(name):match("^([^\t]+)\t([^\t]+)\t(.*)$")
    if action == "count" then
      context:set_property("gray_learning_count", tostring(M.count(text)))
      context:set_property("gray_learning_result", "ok")
      return
    end
    local ok = action and M.apply(action, token, text)
    context:set_property("gray_learning_result", ok and "ok" or "error")
  end)
end
function M.processor.func() return 2 end
function M.processor.fini(env) env.connection:disconnect() end

function M.rank(candidates, context, reverse)
  ensure()
  if #candidates == 0 then return candidates end
  local first, last = candidates[1].start, context.caret_pos
  if first >= last then return candidates end
  local input = context.input:sub(first + 1, last)
  if input:find("[^a-z']") then return candidates end
  local present, ranked = {}, {}
  local function add(candidate, injected)
    local complete = candidate.start == first and candidate._end == last
    local text = candidate.text
    local preferred = complete and (personal[text] or fixed[text] or (counts[text] or 0) > 0 or (adjustments[text] or 0) ~= 0)
    if preferred and not injected then
      local label = (personal[text] or fixed[text]) and "个人" or "常用"
      local comment = candidate.comment or ""
      candidate = ShadowCandidate(candidate, "gray_personal", text, comment == "" and label or comment .. " · " .. label, true)
    end
    -- 固定短语也参与累计使用排序；次数相同才保留原候选顺序。
    ranked[#ranked + 1] = {candidate = candidate, priority = preferred and 1 or 0,
      count = preferred and frequency(text) or 0, order = #ranked + 1, injected = injected}
    if complete then present[text] = true end
  end
  for _, candidate in ipairs(candidates) do add(candidate, false) end
  for _, row in ipairs(personal_rows[input:sub(1, 1)] or {}) do
    if not present[row.text] and spelling.match_code(row.code, input) then
      add(Candidate("gray_personal", first, last, row.text, "个人"), true)
      present[row.text] = true
    end
  end
  local bucket = input:sub(1, 1)
  if not learned_rows[bucket] then
    learned_rows[bucket] = {}
    local available = {}; for text, count in pairs(counts) do if count > 0 then available[text] = true end end
    for text, adjustment in pairs(adjustments) do if adjustment ~= 0 then available[text] = true end end
    for text in pairs(available) do
      if not personal[text] then
        local initial = utf8.char(utf8.codepoint(text))
        for reading in reverse:lookup(initial):gmatch("%S+") do
          if reading:sub(1, 1) == bucket then
            learned_rows[bucket][#learned_rows[bucket] + 1] = text
            break
          end
        end
      end
    end
    table.sort(learned_rows[bucket])
  end
  for _, text in ipairs(learned_rows[bucket]) do
    local matches, completion = spelling.match(text, input, reverse, false)
    if not present[text] and matches and not completion then
      add(Candidate("gray_learned", first, last, text, "常用"), true)
      present[text] = true
    end
  end
  table.sort(ranked, function(a, b)
    if a.priority ~= b.priority then return a.priority > b.priority end
    if a.count ~= b.count then return a.count > b.count end
    return a.order < b.order
  end)
  local result, injected = {}, 0
  for _, row in ipairs(ranked) do
    if not row.injected or injected < 16 then
      result[#result + 1] = row.candidate
      if row.injected then injected = injected + 1 end
    end
  end
  context:set_property("gray_learning_revision", tostring(revision))
  return result
end

return M
