-- The ball reports its collisions to the feature test.
local Ball = {}

function Ball:OnCreate()
	self.hits = 0
end

function Ball:OnCollisionBegin(other)
	self.hits = self.hits + 1
	Shared.BallHits = (Shared.BallHits or 0) + 1
	Shared.BallLastHit = other:GetName()
end

function Ball:OnCollisionEnd(other)
	Shared.BallLeft = other:GetName()
end

function Ball:OnDestroy()
	Shared.BallDestroyed = true
end

return Ball
