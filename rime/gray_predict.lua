-- 网络请求在辅助进程中完成；此模块只读取宿主线程设置的结果。
local M = { filter = {} }
local spelling = require("gray_spelling")
local learning = require("gray_learning")

local function quote(value)
  return '"' .. value:gsub('[%z\1-\31\\"]', function(char)
    if char == '\\' then return '\\\\' end
    if char == '"' then return '\\"' end
    return string.format('\\u%04x', char:byte())
  end) .. '"'
end

local function predictions(context)
  local payload = context:get_property("gray_prediction")
  local input, rows = payload:match("^([^\n]*)\n(.*)$")
  if input ~= context.input then return {} end
  local result = {}
  for row in (rows .. "\n"):gmatch("([^\n]+)\n") do
    local fields = {}
    for value in (row .. "\t"):gmatch("([^\t]*)\t") do fields[#fields + 1] = value end
    if #fields ~= 3 or #result >= 8 then return {} end
    local first, last = tonumber(fields[1]), tonumber(fields[2])
    if not first or not last or first < 0 or last <= first or last > #input then return {} end
    result[#result + 1] = { first = first, last = last, text = fields[3] }
  end
  return result
end

function M.filter.init(env)
  local context = env.engine.context
  env.last_input, env.last_caret = context.input, context.caret_pos
  local dictionary = env.engine.schema.config:get_string("gray_prediction/reading_dictionary")
  env.reverse = ReverseDb("build/" .. dictionary .. ".reverse.bin")
  env.property_connection = context.property_update_notifier:connect(function(ctx, name)
    if (name ~= "gray_prediction" and name ~= "gray_local_order") or ctx:get_property(name) == "" then return end
    -- set_property 由原生宿主在引擎线程调用，刷新不需要模拟按键。
    env.refreshing = true
    ctx:refresh_non_confirmed_composition()
    env.refreshing = false
  end)
  env.input_connection = context.update_notifier:connect(function(ctx)
    if env.refreshing then return end
    if ctx.input ~= env.last_input or ctx.caret_pos ~= env.last_caret then
      env.last_input, env.last_caret = ctx.input, ctx.caret_pos
      ctx:set_property("gray_prediction", "")
      ctx:set_property("gray_local_order", "")
      ctx:set_property("gray_preview", "")
    end
  end)
  env.select_connection = context.select_notifier:connect(function(ctx)
    ctx:set_property("gray_prediction", "")
    ctx:set_property("gray_local_order", "")
    ctx:set_property("gray_preview", "")
  end)
end

function M.filter.fini(env)
  env.property_connection:disconnect()
  env.input_connection:disconnect()
  env.select_connection:disconnect()
end

local function ordinary(candidate)
  if learning.is_fixed(candidate.text) then return false end
  local original = candidate:get_genuine()
  local kind = original and original.type or candidate.type
  if kind ~= "phrase" and kind ~= "sentence" and kind ~= "user_phrase" and kind ~= "completion"
      and kind ~= "correction" and kind ~= "gray_personal" and kind ~= "gray_learned" then return false end
  for _, cp in utf8.codes(candidate.text) do
    if cp >= 0x3400 and cp <= 0x9fff or cp >= 0xf900 and cp <= 0xfaff or cp >= 0x20000 and cp <= 0x323af then
      return true
    end
  end
  return false
end

local function local_rank(translation, env, context, limit)
  local buffered, native, rows, spans = {}, {}, {}, {}
  local seen, rank_ids = {}, {}
  local ordinary_count = 0
  local function identity(c) return c.text .. ":" .. c.start .. ":" .. c._end end
  local function emit(c, id)
    -- Only the scoring window needs identity metadata. Tail candidates stay in
    -- the original stream and are still indexed by Rime when the user pages.
    if #spans < 384 then
      spans[#spans+1] = string.format('{"start":%d,"end":%d,"kind":"native","native_index":%d}', c.start, c._end, id or -1)
      context:set_property("gray_candidate_spans", "[" .. table.concat(spans, ",") .. "]")
    end
    yield(c)
  end
  local function flush()
    -- Reuse dictionary injections and native objects from the established filter.
    for _, c in ipairs(learning.rank(buffered, context, env.reverse)) do
      local key = identity(c)
      if not seen[key] then
        seen[key] = true
        native[#native+1] = c
        local allowed = c.type ~= "correction" or context:get_property("gray_allow_corrections") ~= "0"
        if #rows < limit and allowed and ordinary(c) and c._end > c.start and c._end <= #context.input then
          local id = #rows
          rank_ids[#native] = id
          rows[#rows+1] = string.format('{"id":%d,"text":%s,"start":%d,"end":%d,"type":%s}',
            id, quote(c.text), c.start, c._end, quote(c.type or ""))
        end
      end
    end
    context:set_property("gray_rank_candidates", "[" .. table.concat(rows, ",") .. "]")
    local sequence, used, objects = {}, {}, {}
    for index, id in pairs(rank_ids) do objects[id] = native[index] end
    local order = context:get_property("gray_local_order") or ""
    for value in order:gmatch("(%d+),") do
      local id = tonumber(value)
      if not objects[id] or used[id] then sequence = {}; break end
      used[id] = true
      sequence[#sequence+1] = id
    end
    if #sequence ~= #rows then sequence = {} end
    local position = 1
    for index, c in ipairs(native) do
      local id = rank_ids[index]
      if id and #sequence > 0 then
        id = sequence[position]
        c = objects[id]
        position = position+1
      end
      emit(c,id)
    end
  end
  context:set_property("gray_candidate_spans", "[]")
  context:set_property("gray_rank_candidates", "[]")
  local flushed = false
  for candidate in translation:iter() do
    if not flushed and ordinary_count < limit and #buffered < 256 then
      buffered[#buffered+1] = candidate
      if ordinary(candidate) then ordinary_count = ordinary_count+1 end
    else
      if not flushed then flush(); flushed = true end
      local key = identity(candidate)
      if not seen[key] then
        -- Rime's upstream uniquifier handles tail-to-tail duplicates.
        emit(candidate)
      end
    end
  end
  if not flushed then flush() end
end

function M.filter.func(translation, env)
  local context = env.engine.context
  local limit = tonumber(context:get_property("gray_local_pool"))
  if (limit == 32 or limit == 64 or limit == 128) and context.input:match("^[a-z']+$") then
    return local_rank(translation, env, context, limit)
  end
  local words = predictions(context)
  local cloud_first = context:get_property("gray_cloud_first") == "1"
  local buffered, spans = {}, {}
  local lookahead, needed, remaining = {}, {}, 0
  local function key(text, first, last) return text .. ":" .. first .. ":" .. last end
  local function identity(candidate) return key(candidate.text, candidate.start, candidate._end) end
  if cloud_first then
    for _, word in ipairs(words) do
      local id = key(word.text, word.first, word.last)
      if not needed[id] then needed[id] = true; remaining = remaining + 1 end
    end
  end
  local emitted = {}
  local flushed = false
  local tail_index = 0
  local function emit(candidate, native_index)
    local id = identity(candidate)
    if emitted[id] then return false end
    emitted[id] = true
    local kind = native_index == -1 and "temporary" or "native"
    spans[#spans + 1] = string.format('{"start":%d,"end":%d,"kind":"%s","native_index":%d}', candidate.start, candidate._end, kind, native_index)
    context:set_property("gray_candidate_spans", "[" .. table.concat(spans, ",") .. "]")
    yield(candidate)
    return true
  end
  local function flush()
    -- 此时表情、繁简转换和原生去重均已完成，AI 不参与此前的候选生成。
    local locals, used, used_words = learning.rank(buffered, context, env.reverse), {}, {}
    local native_rows = {}
    for index, candidate in ipairs(locals) do
      native_rows[#native_rows + 1] = string.format('{"text":%s,"comment":%s,"start":%d,"end":%d,"native_index":%d}', quote(candidate.text), quote(candidate.comment or ""), candidate.start, candidate._end, index - 1)
    end
    context:set_property("gray_native_candidates", "[" .. table.concat(native_rows, ",") .. "]")
    -- Preserve native identity even for a recommendation beyond the ranked prefix.
    if #lookahead > 0 then
      local native = {}
      for _, candidate in ipairs(locals) do native[identity(candidate)] = true end
      for _, candidate in ipairs(lookahead) do
        local id = identity(candidate)
        if not native[id] then locals[#locals + 1] = candidate; native[id] = true end
      end
    end
    tail_index = #locals
    local accepted, rejected = 0, {}
    if not cloud_first and #locals > 0 then
      emit(locals[1], 0)
      used[1] = true
      used_words[identity(locals[1])] = true
    end
    for _, word in ipairs(words) do
      local chosen, chosen_index = nil, nil
      local reason = ""
      for index, candidate in ipairs(locals) do
        if candidate.text == word.text and candidate.start == word.first and candidate._end == word.last then
          chosen, chosen_index = candidate, index
          break
        end
      end
      if not chosen then
        local valid, completion, corrected
        valid, completion, corrected, reason = spelling.match(word.text, context.input:sub(word.first + 1, word.last), env.reverse, context:get_property("gray_allow_corrections") == "1")
        local association = false
        if not valid and reason ~= "invalid_text_length" and context:get_property("gray_allow_associations") == "1"
            and context:get_property("gray_association_input") == context.input .. "\t" .. context.caret_pos then
          -- 联想不要求中文读音对应输入；仍由宿主限制文本格式、范围和有效请求。
          valid, association = true, true
        end
        if valid then
          local label = association and "AI 联想" or corrected and "AI 纠错" or completion and "AI 补全" or "AI"
          chosen = Candidate("gray_prediction", word.first, word.last, word.text, label)
        end
      end
      if chosen then
        accepted = accepted + 1
        local key = identity(chosen)
        if not used_words[key] and not used[chosen_index] then
          if chosen_index then
            -- ShadowCandidate 保留原候选身份，学习由确认上屏的事件记录负责。
            chosen = ShadowCandidate(chosen, "gray_existing", chosen.text, "AI", true)
            used[chosen_index] = true
          end
          used_words[key] = true
          emit(chosen, chosen_index and chosen_index - 1 or -1)
        end
      else
        rejected[#rejected + 1] = quote(reason ~= "" and reason or "candidate_span_unavailable")
      end
    end
    context:set_property("gray_diagnostics", string.format('{"received":%d,"accepted":%d,"rejections":[%s]}', #words, accepted, table.concat(rejected, ",")))
    for index = cloud_first and 1 or 2, #locals do
      if not used[index] then emit(locals[index], index - 1) end
    end
    flushed = true
  end
  context:set_property("gray_candidate_spans", "[]")
  for candidate in translation:iter() do
    if not flushed and (#buffered < 32 or remaining > 0) then
      local target = #buffered < 32 and buffered or lookahead
      target[#target + 1] = candidate
      local id = identity(candidate)
      if needed[id] then needed[id] = nil; remaining = remaining - 1 end
    else
      if not flushed then flush() end
      if emit(candidate, tail_index) then tail_index = tail_index + 1 end
    end
  end
  if not flushed then flush() end
end

return M
