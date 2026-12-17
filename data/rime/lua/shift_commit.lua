-- shift_commit.lua —— 组字中按 Shift（松开）→ 原始拼音串直接上屏
-- 需求来源：Windows 版行为对齐（用户反馈 2026-12-17）。
-- rime 默认：ascii_composer 在 Shift 松开时清空组字并切换英文——
-- 拼音串因此丢失。本 processor 注册在 processors 列表最前，抢先拦截。
--
-- 返回值约定：1 = kAccepted（已处理），2 = kNoProcess（透传）
--
-- 调试开关：设环境变量 MOQI_SHIFT_DEBUG=1 时写 /tmp/moqi-shift-commit.log

local log_fd = nil
local function debug_log(msg)
  if os.getenv("MOQI_SHIFT_DEBUG") ~= "1" then return end
  if not log_fd then
    log_fd = io.open("/tmp/moqi-shift-commit.log", "a")
  end
  if log_fd then
    log_fd:write(os.date("%H:%M:%S ") .. msg .. "\n")
    log_fd:flush()
  end
end

local function is_shift_repr(repr)
  if not repr then return false end
  if repr:find("Control") or repr:find("Alt") or repr:find("Super") then
    return false
  end
  return repr:find("Shift") ~= nil
end

local function handler(key, env)
  local ctx = env.engine.context
  local repr = key:repr()
  debug_log("key repr=" .. tostring(repr) .. " release=" .. tostring(key:release())
            .. " composing=" .. tostring(ctx:is_composing()))
  if key:release() and is_shift_repr(repr) and ctx:is_composing() then
    local input = ctx.input
    if input and #input > 0 then
      debug_log("commit raw input: " .. input)
      ctx:commit_text(input)
      ctx:clear()
      return 1  -- kAccepted
    end
  end
  return 2  -- kNoProcess
end

return { func = handler }
