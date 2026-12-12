-- GM 6L transmission general status (0x1F5). Commanded gear is the
-- automatic shift destination. Driver target gear is a separate signal.
-- retardAmount uses RPM (X) and MAP in kPa (Y). Cells are positive degrees
-- of retard, sampled at each upshift command. Zero requests no retard.
local retardTable = findTableIndex("retardAmount")
local retardSeconds = 0.50

global_can_data = {}

local shiftTimer = Timer.new()
local haveUpshift = false
local appliedDegrees = 0
local lastEstimated, lastCommanded, lastDirection, lastDriverTarget

local function clearRetard()
    if appliedDegrees > 0 then
        setTimingAdd(0)
        appliedDegrees = 0
        print("TCU 1F5 timing retard cleared")
    end
end

local function onTransmissionStatus(bus, id, dlc, data)
    if dlc < 3 then
        return
    end

    -- rusEFI Lua indexes the CAN payload from 1.
    local estimated = data[1] % 16
    local commanded = data[2] % 16
    local direction = math.floor(data[2] / 16) % 4
    local driverTarget = data[3] % 16

    if estimated == lastEstimated and commanded == lastCommanded and
        direction == lastDirection and driverTarget == lastDriverTarget then
        return
    end

    -- Seed the first frame. A subsequent 2->3 command is a new event
    -- even when direction stays at 1 and estimated gear still reads 1.
    if lastCommanded and commanded ~= lastCommanded then
        if direction == 1 and lastCommanded >= 1 and
            commanded > lastCommanded and commanded <= 6 then
            shiftTimer:reset()
            haveUpshift = true
            local rpm = getSensor("Rpm")
            local map = getSensor("Map")
            local retardDegrees = retardTable and rpm and map and table3d(retardTable, rpm, map)
            if not retardDegrees or retardDegrees <= 0 then
                clearRetard()
            elseif retardDegrees ~= appliedDegrees then
                setTimingAdd(-retardDegrees)
                appliedDegrees = retardDegrees
                print("TCU 1F5 timing retard applied: " .. retardDegrees .. " deg")
            end
        else
            clearRetard()
        end
    end

    if estimated == commanded or direction ~= 1 then
        clearRetard()
    end

    local age = haveUpshift and math.floor(shiftTimer:getElapsedSeconds() * 1000) or nil
    print("TCU 1F5 est=" .. estimated .. " cmd=" .. commanded ..
        " dir=" .. direction .. " driverTarget=" .. driverTarget ..
        " msSinceUpshift=" .. (age or "n/a"))

    lastEstimated, lastCommanded = estimated, commanded
    lastDirection, lastDriverTarget = direction, driverTarget
end

canRxAdd(0x1F5, onTransmissionStatus)
setTickRate(100)

function onTick()
    -- Release the timing offset even if no further CAN frames arrive.
    if appliedDegrees > 0 and shiftTimer:getElapsedSeconds() >= retardSeconds then
        clearRetard()
    end
end
