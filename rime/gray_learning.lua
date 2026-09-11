-- 个人词优先；新学习按上屏事件保存，删除或改写时撤销对应的一次学习。
local M = { translator = {}, processor = {} }
local spelling = require("gray_spelling")
local database, counts, personal, personal_rows = nil, {}, {}, {}
local fixed = {}
local learned_rows, revision = {}, 0

local function valid_text(text)
  local length = utf8.len(text)
  return length and length > 0 and length <= 128 and not text:find("[%z\1-\31]")
end

local function ensure()
  if database then return end
  local db = LevelDb("gray_learning")
  assert(db and db:open(), "gray_learning_open_failed")
  for _, value in db:query("event/"):iter() do
    local active, text = value:match("^([01])\t(.*)$")
    if active == "1" and valid_text(text) then counts[text] = (counts[text] or 0) + 1 end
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
        local text = line:match("^([^#][^\t]*)\t")
        if text then fixed[text] = true end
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
    if not valid_text(text) or not database:update(key, "1\t" .. text) then return false end
    counts[text] = (counts[text] or 0) + 1
  elseif action == "undo" then
    if not previous then return database:update(key, "0\t") end
    local active, word = previous:match("^([01])\t(.*)$")
    if active ~= "1" then return true end
    if not database:update(key, "0\t") then return false end
    counts[word] = math.max(0, (counts[word] or 0) - 1)
  else return false end
  learned_rows = {}; revision = revision + 1
  return true
end

function M.count(text) ensure(); return counts[text] or 0 end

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
  env.connection = env.engine.context.property_update_notifier:connect(function(context, name)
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
    local preferred = complete and (personal[text] or (counts[text] or 0) > 0)
    local pinned = complete and fixed[text]
    if preferred and not injected then
      local label = personal[text] and "个人" or "常用"
      local comment = candidate.comment or ""
      candidate = ShadowCandidate(candidate, "gray_personal", text, comment == "" and label or comment .. " · " .. label, true)
    end
    ranked[#ranked + 1] = {candidate = candidate, priority = pinned and 2 or preferred and 1 or 0,
      count = preferred and not pinned and (counts[text] or 0) or 0, order = #ranked + 1, injected = injected}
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
    for text, count in pairs(counts) do
      if count > 0 and not personal[text] then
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
