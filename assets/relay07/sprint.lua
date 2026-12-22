-- Reverse the route and slow down sentries.
if tick == 1 then
    emit("order", 4)
end

if (tick - 1) % period == 0 then
    local target = 3 - waves % 3
    emit("pulse", target, 18)
    emit("award", 100 + powered * 20)
end

emit("pace", 1.6, 0.55)
