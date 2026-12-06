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
    if name ~= "gray_prediction" or ctx:get_property(name) == "" then return end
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
      ctx:set_property("gray_preview", "")
    end
  end)
  env.select_connection = context.select_notifier:connect(function(ctx)
    ctx:set_property("gray_prediction", "")
    ctx:set_property("gray_preview", "")
  end)
end

function M.filter.fini(env)
  env.property_connection:disconnect()
  env.input_connection:disconnect()
  env.select_connection:disconnect()
end

function M.filter.func(translation, env)
  local context = env.engine.context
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
