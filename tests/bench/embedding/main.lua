local Mover = {}
Mover.__index = Mover
function Mover:step()
    self.x = self.x + 3
    self.y = self.y + 5
    if self.x >= 1000 then self.x = self.x - 1000 end
    if self.y >= 1000 then self.y = self.y - 1000 end
    return self.x + self.y
end
local held
function tick(n) return n * 3 + 1 end
function count(n)
    local s, x = 0, 0
    while n > 0 do
        x = x + 17
        if x >= 1009 then x = x - 1009 end
        s = s + x
        n = n - 1
    end
    return s
end
function fib(n)
    if n < 2 then return n end
    return fib(n-1) + fib(n-2)
end
function fill(n)
    local a = {}
    local i, x = 1, 0
    while i <= n do
        a[i] = x
        x = x + 1
        if x == 251 then x = 0 end
        i = i + 1
    end
    held = a
    return #a
end
function lists(n)
    local a, i, s = held, 1, 0
    local p = 0
    while p < 6 do
        i = 1
        while i <= n do
            local v = a[i] + 1
            a[i] = v
            s = s + v
            i = i + 1
        end
        p = p + 1
    end
    return s
end
function motion(n)
    local b, s = setmetatable({x = 3, y = 7}, Mover), 0
    while n > 0 do
        s = s + b:step()
        n = n - 1
    end
    return s
end
function size(n) return #held + n end
function clearData(n) held = nil return n end
