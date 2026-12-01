-- Small assertion helpers for the feature test (loaded with require, which is itself tested).
local Checks = {}
local results

function Checks.Begin(table)
	results = table
end

function Checks.Check(name, condition)
	if condition then
		results.passed = results.passed + 1
	else
		results.failures[#results.failures + 1] = name
		Log.Error("FAIL " .. name)
	end
end

function Checks.Near(name, value, expected, tolerance)
	Checks.Check(name, type(value) == "number" and math.abs(value - expected) <= (tolerance or 1e-4))
end

-- The function must raise a Lua error.
function Checks.Raises(name, fn)
	local ok = pcall(fn)
	Checks.Check(name, not ok)
end

function Checks.Skip(name, reason)
	results.skipped[#results.skipped + 1] = name .. ": " .. reason
	Log.Warn("SKIP " .. name .. ": " .. reason)
end

return Checks
