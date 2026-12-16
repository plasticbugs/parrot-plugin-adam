-- a snapshot every SNAP_EVERY frames (test/adam/mame.sh), and the frame count for the scripts after this
local every = tonumber(os.getenv("SNAP_EVERY") or "600")
if not _G.adam_frames then
  _G.adam_frames = 0
  emu.register_frame_done(function()
    _G.adam_frames = _G.adam_frames + 1
    if every > 0 and _G.adam_frames % every == 0 then manager.machine.video:snapshot() end
  end)
end
