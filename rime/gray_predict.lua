-- 网络请求在辅助进程中完成；此模块只读取宿主线程设置的结果。
local M = { translator = {}, filter = {} }
local spelling = require("gray_spelling")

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

function M.translator.init(env)
  local dictionary = env.engine.schema.config:get_string("gray_prediction/reading_dictionary")
  env.reverse = ReverseDb("build/" .. dictionary .. ".reverse.bin")
end

function M.translator.func(input, segment, env)
  for index, word in ipairs(predictions(env.engine.context)) do
    if word.first == segment.start and word.last == segment._end then
      local valid, completion, corrected = spelling.match(word.text, input, env.reverse, env.engine.context:get_property("gray_allow_corrections") == "1")
      if valid then
        local label = corrected and "AI 纠错" or completion and "AI 补全" or "AI"
        local candidate = Candidate("gray_prediction_" .. index, segment.start, segment._end, word.text, label)
        candidate.quality = 1000000 - index
        yield(candidate)
      end
    end
  end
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
  local buffered, spans = {}, {}
  local flushed = false
  local tail_index = 0
  local function emit(candidate, native_index)
    local kind = native_index == -1 and "temporary" or "native"
    spans[#spans + 1] = string.format('{"start":%d,"end":%d,"kind":"%s","native_index":%d}', candidate.start, candidate._end, kind, native_index)
    context:set_property("gray_candidate_spans", "[" .. table.concat(spans, ",") .. "]")
    yield(candidate)
  end
  local function flush()
    local locals, proposed, used, used_words = {}, {}, {}, {}
    for _, candidate in ipairs(buffered) do
      local index = tonumber(candidate.type:match("^gray_prediction_(%d+)$"))
      if index then proposed[index] = candidate
      else locals[#locals + 1] = candidate end
    end
    tail_index = #locals
    local native_rows = {}
    for index, candidate in ipairs(locals) do
      native_rows[#native_rows + 1] = string.format('{"text":%s,"comment":%s,"start":%d,"end":%d,"native_index":%d}', quote(candidate.text), quote(candidate.comment or ""), candidate.start, candidate._end, index - 1)
    end
    context:set_property("gray_native_candidates", "[" .. table.concat(native_rows, ",") .. "]")
    local accepted, rejected = 0, {}
    if #locals > 0 then
      emit(locals[1], 0)
      used[1] = true
      used_words[locals[1].text .. ":" .. locals[1].start .. ":" .. locals[1]._end] = true
    end
    for suggestion_index, word in ipairs(words) do
      local chosen, chosen_index = nil, nil
      for index, candidate in ipairs(locals) do
        if candidate.text == word.text and candidate.start == word.first and candidate._end == word.last then
          chosen, chosen_index = candidate, index
          break
        end
      end
      if not chosen then chosen = proposed[suggestion_index] end
      if chosen then
        accepted = accepted + 1
        local key = chosen.text .. ":" .. chosen.start .. ":" .. chosen._end
        if not used_words[key] and not used[chosen_index] then
          if chosen_index then
            -- ShadowCandidate 保留真实候选，Rime 仍能沿原生路径学习。
            chosen = ShadowCandidate(chosen, "gray_existing", chosen.text, "AI", true)
            used[chosen_index] = true
          end
          used_words[key] = true
          emit(chosen, chosen_index and chosen_index - 1 or -1)
        end
      else
        local _, _, _, reason = spelling.match(word.text, context.input:sub(word.first + 1, word.last), env.reverse, context:get_property("gray_allow_corrections") == "1")
        rejected[#rejected + 1] = quote(reason ~= "" and reason or "candidate_span_unavailable")
      end
    end
    context:set_property("gray_diagnostics", string.format('{"received":%d,"accepted":%d,"rejections":[%s]}', #words, accepted, table.concat(rejected, ",")))
    for index = 2, #locals do
      if not used[index] then emit(locals[index], index - 1) end
    end
    flushed = true
  end
  context:set_property("gray_candidate_spans", "[]")
  for candidate in translation:iter() do
    if not flushed and #buffered < 32 then buffered[#buffered + 1] = candidate
    else
      if not flushed then flush() end
      if not candidate.type:match("^gray_prediction_") then emit(candidate, tail_index); tail_index = tail_index + 1 end
    end
  end
  if not flushed then flush() end
end

return M
