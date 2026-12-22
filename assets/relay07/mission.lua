-- Pulse relay  /  60 Hz
if tick == 1 then
    emit("order", 4)
end

if (tick - 1) % period == 0 then
    local target = waves % 3 + 1
    emit("pulse", target, 14)
    emit("award", 50 + powered * 10)
end

if alert > 0.3 then
    emit("pace", 1.4, 0.50)
else
    emit("pace", 1.1, 0.85)
end
