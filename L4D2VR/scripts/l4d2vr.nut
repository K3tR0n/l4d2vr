// L4D2 VR: silahi elle birakma ve yerden alma. Mod tarafindan cagrilir (vr_grab.cpp).
// left4dead2/scripts/vscripts klasorunde durur.

if (!("L4D2VR" in getroottable()))
{
	::L4D2VR <-
	{
		// Avuc icinden bu kadar uzaktaki esyalar alinabilir (43 birim = 1 metre)
		GrabRadius = 36.0

		// Bunlar silah degil, elle degil kullanma tusuyla alinir
		Ignored = ["ammo_spawn", "gascan", "propane", "oxygen", "gnome", "cola", "firework", "scavenge"]

		Before = {}

		// Yumruk: ilk vurus dusurur, sonrakiler sansa bagli oldurur, sonuncusu kesin oldurur
		PunchReach = 36.0
		PunchKillChance = 40 // yuzde
		PunchKillHits = 5
		Punched = {}

		function Inventory(player)
		{
			local items = {}
			GetInvTable(player, items)
			return items
		}

		function IsItem(entity)
		{
			local name = entity.GetClassname()
			if (name.find("weapon_") != 0)
				return false
			foreach (part in Ignored)
			{
				if (name.find(part) != null)
					return false
			}
			return !IsHidden(entity) && NetProps.GetPropEntity(entity, "m_hOwnerEntity") == null
		}

		function InSlot(player, slot)
		{
			local items = Inventory(player)
			local key = "slot" + (slot - 1)
			return key in items ? items[key] : null
		}

		function Same(a, b)
		{
			return a != null && b != null && a.IsValid() && b.IsValid() && a.GetEntityIndex() == b.GetEntityIndex()
		}

		// Oyun her yuvada tek esya tutar. Oburu eldeki ayni yuvadan ikinci esya, gorunmez
		// halde burada bekler ve gerekince envanterdekiyle yer degistirir.
		Stash = {}
		KeepSlot = 0
		KeepItem = null
		BusyUntil = 0.0
		EquipSlot = 0
		EquipItem = null
		EquipTries = 0

		function IsHidden(entity)
		{
			return (NetProps.GetPropInt(entity, "m_fEffects") & 32) != 0 // EF_NODRAW
		}

		function SetHidden(entity, hidden)
		{
			local effects = NetProps.GetPropInt(entity, "m_fEffects")
			NetProps.SetPropInt(entity, "m_fEffects", hidden ? effects | 32 : effects & ~32)
		}

		// Kayitlar left4dead2/ems/l4d2vr.txt dosyasina yazilir
		LogText = ""
		function Log(text)
		{
			LogText += Time() + " " + text + "\n"
			if (LogText.len() > 12000)
				LogText = LogText.slice(LogText.len() - 8000)
			StringToFile("l4d2vr.txt", LogText)
		}

		function Describe(player)
		{
			local text = ""
			foreach (slot, item in Inventory(player))
			{
				if (item != null)
					text += " " + slot + "=" + item.GetClassname() + "#" + item.GetEntityIndex()
			}
			foreach (place, item in Rack)
				text += " govde" + place + "=" + (item.IsValid() ? item.GetClassname() + "#" + item.GetEntityIndex() : "GECERSIZ")
			foreach (slot, record in Stash)
				text += " sakli" + slot + "=" + (record.pistols > 0 ? "tabanca x" + record.pistols : (record.entity != null && record.entity.IsValid() ? record.entity.GetClassname() + "#" + record.entity.GetEntityIndex() : "GECERSIZ"))
			return text
		}

		function SlotOf(name)
		{
			local slots = {
				weapon_pistol = 2, weapon_pistol_magnum = 2, weapon_melee = 2, weapon_chainsaw = 2,
				weapon_molotov = 3, weapon_pipe_bomb = 3, weapon_vomitjar = 3,
				weapon_first_aid_kit = 4, weapon_defibrillator = 4,
				weapon_upgradepack_incendiary = 4, weapon_upgradepack_explosive = 4,
				weapon_pain_pills = 5, weapon_adrenaline = 5
			}
			if (name in slots)
				return slots[name]
			return 1
		}

		// Yerdeki esyanin alininca ne olacagi. "weapon_spawn" her silah olabilir, hangisi oldugu
		// numarasindan anlasilir.
		function ItemName(entity)
		{
			local name = entity.GetClassname()
			if (name == "weapon_spawn")
			{
				local others = {
					[1] = "weapon_pistol", [12] = "weapon_first_aid_kit", [13] = "weapon_molotov",
					[14] = "weapon_pipe_bomb", [15] = "weapon_pain_pills", [19] = "weapon_melee",
					[20] = "weapon_chainsaw", [23] = "weapon_adrenaline", [24] = "weapon_defibrillator",
					[25] = "weapon_vomitjar", [30] = "weapon_upgradepack_incendiary",
					[31] = "weapon_upgradepack_explosive", [32] = "weapon_pistol_magnum"
				}
				local id = NetProps.GetPropInt(entity, "m_weaponID")
				return id in others ? others[id] : "weapon_primary" + id
			}
			local at = name.find("_spawn")
			return at != null ? name.slice(0, at) : name
		}

		function IsPair(pistol)
		{
			return NetProps.GetPropInt(pistol, "m_isDualWielding") > 0 || NetProps.GetPropInt(pistol, "m_hasDualWeapons") > 0
		}

		function LoosePistols()
		{
			local found = {}
			local entity = null
			while ((entity = Entities.FindByClassname(entity, "weapon_pistol")) != null)
			{
				if (NetProps.GetPropEntity(entity, "m_hOwnerEntity") == null)
					found[entity.GetEntityIndex()] <- entity
			}
			return found
		}

		// Yuvada bekleyeni gercekten yere birakir
		function Discard(player, slot, position, velocity)
		{
			if (!(slot in Stash))
				return
			local record = Stash[slot]
			delete Stash[slot]
			local item = record.entity
			if (record.pistols > 0)
				item = SpawnEntityFromTable("weapon_pistol", { origin = position })
			if (item == null || !item.IsValid())
				return
			SetHidden(item, false)
			Throw(player, item, position, velocity)
		}

		// Envanterdeki esyayi saklar. Tabancalar yeniden verilebildigi icin silinir, cift
		// tabancayi oyun yere birakinca ikiye boler.
		function PutAway(player, slot)
		{
			local item = InSlot(player, slot)
			if (item == null)
				return
			Discard(player, slot, player.EyePosition(), Vector(0, 0, 0))

			local name = item.GetClassname()
			local record = { entity = item, pistols = 0, clip = 0 }
			if (name == "weapon_pistol")
			{
				record.entity = null
				record.pistols = IsPair(item) ? 2 : 1
				record.clip = NetProps.GetPropInt(item, "m_iClip1")
				local before = LoosePistols()
				player.DropItem(name)
				foreach (index, pistol in LoosePistols())
				{
					if (!(index in before))
						pistol.Kill()
				}
			}
			else
			{
				player.DropItem(name)
				if (item.IsValid())
					SetHidden(item, true)
			}
			Stash[slot] <- record
			Log("saklandi: " + name + " yuva " + slot + " tabanca " + record.pistols + " |" + Describe(player))
		}

		// Govdedeki uzun silahlar (0 sirt, 1 gogus, 2 yedek). Oyunun yuvasi bir tane, fazlasi
		// burada gorunmez bekler. Sahibi oyuncu gorunur ki botlar almasin.
		Rack = {}
		ParkedPlace = -1
		EquipRack = -1
		IsRestoring = false

		function Park(place, isStashed)
		{
			local player = GetListenServerHost()
			if (player == null)
				return false
			local item = null
			if (isStashed)
			{
				if (!(1 in Stash))
					return false
				item = Stash[1].entity
				delete Stash[1]
			}
			else
			{
				item = InSlot(player, 1)
				if (item == null)
					return false
				player.DropItem(item.GetClassname())
			}
			if (item == null || !item.IsValid())
				return false
			DropRacked(player, place)
			SetHidden(item, true)
			NetProps.SetPropEntity(item, "m_hOwnerEntity", player)
			Rack[place] <- item
			ParkedPlace = isStashed ? -1 : place
			Log("govdeye: " + item.GetClassname() + " yer " + place + " |" + Describe(player))
			return true
		}

		// Govdedeki silahi envantere alir. worn: envanterdeki de govdedeyse onun yeri, eldeyse -1
		function Unpark(place, worn)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			ParkedPlace = -1
			if (!(place in Rack) || !Rack[place].IsValid())
			{
				Log("govdede silah yok, yer " + place)
				if (place in Rack)
					delete Rack[place]
				return
			}
			local item = Rack[place]
			delete Rack[place]
			if (item.GetEntityIndex() in Reloads)
				delete Reloads[item.GetEntityIndex()]
			if (InSlot(player, 1) != null)
			{
				if (worn >= 0)
					Park(worn, 0)
				else
				{
					PutAway(player, 1)
					ParkedPlace = -2 // elde bekleyen
				}
			}
			StartEquip(item, place)
		}

		function StartEquip(item, place)
		{
			NetProps.SetPropEntity(item, "m_hOwnerEntity", null)
			SetHidden(item, false)
			EquipSlot = 1
			EquipItem = { entity = item, pistols = 0, clip = 0 }
			EquipTries = 0
			EquipRack = place
			TryEquip()
		}

		// Yenisi alinamadi, yer acmak icin kaldirilan geri gelsin
		function BringBack()
		{
			local player = GetListenServerHost()
			local place = ParkedPlace
			ParkedPlace = -1
			if (player == null || InSlot(player, 1) != null)
				return false
			if (place in Rack)
			{
				Unpark(place, -1)
				return true
			}
			if (place == -2 && 1 in Stash)
			{
				Equip(1)
				return true
			}
			return false
		}

		function DropRacked(player, place)
		{
			if (!(place in Rack))
				return
			local item = Rack[place]
			delete Rack[place]
			if (!item.IsValid())
				return
			NetProps.SetPropEntity(item, "m_hOwnerEntity", null)
			SetHidden(item, false)
			Throw(player, item, player.EyePosition() - Vector(0, 0, 20.0), Vector(0, 0, 0))
		}

		function DropRack()
		{
			local player = GetListenServerHost()
			for (local place = 0; player != null && place < 3; place++)
				DropRacked(player, place)
		}

		// Saklanan esyayi envantere alir, envanterdekini saklar
		function Equip(slot)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			if (!(slot in Stash))
			{
				Log("yuva " + slot + " icin saklanan yok")
				return
			}

			local record = Stash[slot]
			delete Stash[slot]
			// Etkin silah olunca dolumu oyun yapar
			local key = record.pistols > 0 ? "tabanca" : (record.entity != null && record.entity.IsValid() ? record.entity.GetEntityIndex() : -1)
			if (key in Reloads)
				delete Reloads[key]
			PutAway(player, slot)

			EquipRack = -1
			EquipSlot = slot
			EquipItem = record
			EquipTries = 0
			if (record.entity != null && record.entity.IsValid())
				SetHidden(record.entity, false)
			TryEquip()
		}

		function TryEquip()
		{
			local player = GetListenServerHost()
			if (player == null || EquipItem == null)
				return

			local record = EquipItem
			local current = InSlot(player, EquipSlot)
			local isDone = record.pistols > 0
				? current != null && current.GetClassname() == "weapon_pistol"
				: Same(current, record.entity)
			if (isDone)
			{
				if (record.pistols > 1 && !IsPair(current))
					player.GiveItem("pistol")
				if (record.pistols > 0)
					NetProps.SetPropInt(current, "m_iClip1", record.clip)
				player.SwitchToItem(current.GetClassname())
				Ready()
				DoEntFire("!self", "RunScriptCode", "::L4D2VR.Ready()", 0.05, player, player)
				Log("geri alindi: " + current.GetClassname() + " deneme " + EquipTries + " |" + Describe(player))
				EquipItem = null
				ParkedPlace = -1
				IsRestoring = false
				return
			}

			if (EquipTries++ >= 8)
			{
				Log("geri alinamadi, yuvada: " + (current == null ? "bos" : current.GetClassname()) + " |" + Describe(player))
				local isRacked = EquipRack >= 0
				EquipItem = null
				if (record.entity != null && record.entity.IsValid())
					SetHidden(record.entity, true)
				if (isRacked && record.entity.IsValid())
				{
					NetProps.SetPropEntity(record.entity, "m_hOwnerEntity", player)
					Rack[EquipRack] <- record.entity
				}
				else if (!isRacked)
					Stash[EquipSlot] <- record
				local isRestoring = IsRestoring
				IsRestoring = false
				if (EquipSlot == 1 && !isRestoring && ParkedPlace != -1)
				{
					IsRestoring = true
					BringBack()
				}
				return
			}
			if (record.pistols > 0)
			{
				player.GiveItem(EquipTries % 2 == 1 ? "pistol" : "weapon_pistol")
			}
			else if (record.entity != null && record.entity.IsValid())
			{
				record.entity.SetOrigin(player.EyePosition())
				DoEntFire("!self", "Use", "", 0, player, record.entity)
			}
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.TryEquip()", 0.03, player, player)
		}

		function DropStashed(slot, x, y, z, vx, vy, vz, pitch, yaw, roll)
		{
			local player = GetListenServerHost()
			ThrowAngles = QAngle(pitch, yaw, roll)
			if (player != null)
				Discard(player, slot, Vector(x, y, z), Vector(vx, vy, vz))
			ThrowAngles = null
		}

		function Throw(player, item, hand, velocity)
		{
			item.SetOrigin(IsBlocked(player, hand) ? player.EyePosition() : hand)
			if (ThrowAngles != null)
			{
				try { item.SetAngles(ThrowAngles) }
				catch (error) { Fail("yon", error) }
			}
			local before = SpeedOf(item)
			SetSpeed(item, velocity)
			// Oyun kendi firlatmasini sonradan da ekleyebiliyor
			Thrown = { item = item, velocity = velocity, time = Time() }
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.CheckThrown()", 0.03, player, player)
			Log("birakildi: " + item.GetClassname() + " oyunun hizi " + before.Length().tointeger() + " elin hizi " + velocity.Length().tointeger())
		}

		// Oyun birakilan esyayi hep ileri firlatir. Onun hizi silinir, sadece elinki kalir.
		ThrowAngles = null
		Thrown = null

		function SpeedOf(item)
		{
			local speed = item.GetVelocity()
			try
			{
				local physics = item.GetPhysVelocity()
				if (physics.Length() > speed.Length())
					speed = physics
			}
			catch (error) {}
			return speed
		}

		function SetSpeed(item, velocity)
		{
			item.ApplyAbsVelocityImpulse(velocity - SpeedOf(item))
		}

		function CheckThrown()
		{
			if (Thrown == null || !Thrown.item.IsValid() || NetProps.GetPropEntity(Thrown.item, "m_hOwnerEntity") != null)
				return
			local fall = Vector(0, 0, -800.0 * (Time() - Thrown.time))
			local wanted = Thrown.velocity + fall
			local speed = SpeedOf(Thrown.item)
			if ((speed - wanted).Length() > 60.0 && speed.Length() > wanted.Length() + 40.0)
			{
				Log("hizi duzeltildi: " + speed.Length().tointeger() + " -> " + wanted.Length().tointeger())
				SetSpeed(Thrown.item, wanted)
			}
			Thrown = null
		}

		// Sadece duvarlar. Oyuncunun ayak modeli gibi eklenti parcalari engel sayilmaz.
		function IsBlocked(player, position)
		{
			local trace = { start = player.EyePosition(), end = position, ignore = player, mask = 16387 }
			TraceLine(trace)
			return trace.fraction < 1.0 && "enthit" in trace && trace.enthit != null && trace.enthit.GetClassname() == "worldspawn"
		}

		// Kapilar: el kapiya dogru itince acilir, acik kapi kapanma yonune itilince kapanir.
		// Bos elle kapiyi kavramak (grip) da acip kapatir. Guvenli oda kapisi yanlislikla
		// oynamasin diye sadece kavrayinca calisir.
		DoorReach = 34.0  // grip ile kavrarken elin otesinde bu kadar uzaktaki kapi da olur
		DoorTouch = 10.0   // avuc kapinin yuzune bu kadar yaklasinca degmis sayilir
		DoorGrip = 14.0
		DoorWait = 1.5
		Doors = []
		DoorsUntil = 0.0
		DoorBusy = {}     // kapi -> tekrar kullanilabilecegi an
		ClosedYaw = {}
		LastTouch = {}

		function NearDoors(position)
		{
			if (Time() >= DoorsUntil)
			{
				DoorsUntil = Time() + 0.5
				Doors = []
				foreach (name in ["prop_door_rotating", "prop_door_rotating_checkpoint"])
				{
					local door = null
					while ((door = Entities.FindByClassname(door, name)) != null)
					{
						if ((door.GetOrigin() - position).Length() < 250.0)
							Doors.append(door)
					}
				}
			}
			return Doors
		}

		function DoorBounds(door)
		{
			local low = null
			local high = null
			try
			{
				low = NetProps.GetPropVector(door, "m_Collision.m_vecMins")
				high = NetProps.GetPropVector(door, "m_Collision.m_vecMaxs")
			}
			catch (error) {}
			if (low == null || high == null || high.z - low.z < 40.0 || high.y - low.y < 20.0)
				return { low = Vector(-5, 0, -54), high = Vector(5, 56, 54) }
			return { low = low, high = high }
		}

		// Kapinin kendi eksenlerinde: x yuzune dik, y menteseden kola dogru, z yukari
		function DoorLocal(door, position)
		{
			local offset = position - door.GetOrigin()
			local forward = door.GetForwardVector()
			return Vector(offset.x * forward.x + offset.y * forward.y, offset.y * forward.x - offset.x * forward.y, offset.z)
		}

		function DoorYaw(door)
		{
			local forward = door.GetForwardVector()
			return atan2(forward.y, forward.x) * 57.29578
		}

		function IsOnDoor(door, point, margin)
		{
			local bounds = DoorBounds(door)
			return point.y > bounds.low.y - 2.0 && point.y < bounds.high.y + 3.0
				&& point.z > bounds.low.z && point.z < bounds.high.z
				&& point.x > -margin && point.x < margin
		}

		// 0 kapali, 2 acik, digerleri hareket halinde
		function UseDoor(player, door, how)
		{
			local index = door.GetEntityIndex()
			if (index in DoorBusy && Time() < DoorBusy[index])
				return false
			local state = NetProps.GetPropInt(door, "m_eDoorState")
			if (state != 0 && state != 2)
				return false
			DoorBusy[index] <- Time() + DoorWait
			if (state == 0)
				ClosedYaw[index] <- DoorYaw(door)
			// Botlar da kapilari boyle acip kapatir, "Use" ise yaramiyor
			DoEntFire("!self", state == 0 ? "PlayerOpen" : "PlayerClose", "", 0, player, door)
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.CheckDoor(" + index + "," + state + ")", 0.4, player, player)
			Log("kapi " + how + ": " + door.GetClassname() + "#" + index + (state == 0 ? " aciliyor" : " kapaniyor"))
			return true
		}

		// Gozden ele dogru bakinca (biraz da otesine) ilk rastlanan kapi. Oyuncunun uzerindeki
		// eklenti parcalari atlanir.
		function DoorInReach(player, hand, extra)
		{
			local eye = player.EyePosition()
			local direction = hand - eye
			local length = direction.Length()
			if (length < 1.0)
				return null
			direction = direction * (1.0 / length)
			local start = eye
			local skip = player
			for (local i = 0; i < 5; i++)
			{
				local trace = { start = start, end = hand + direction * extra, ignore = skip, mask = 33570827 }
				TraceLine(trace)
				if (trace.fraction >= 1.0 || !("enthit" in trace) || trace.enthit == null)
					return null
				local name = trace.enthit.GetClassname()
				if (name.find("prop_door_rotating") == 0)
					return { door = trace.enthit, position = trace.pos }
				if (name == "worldspawn")
					return null
				start = trace.pos + direction * 1.0
				skip = trace.enthit
			}
			return null
		}

		Failures = 0
		function Fail(where, error)
		{
			if (Failures++ < 20)
				Log("HATA " + where + ": " + error)
		}

		// Kapi bulunamayinca nedeni anlasilsin
		DoorLogs = 30
		function LogDoors(player, hand)
		{
			if (DoorLogs-- <= 0)
				return
			local eye = player.EyePosition()
			local trace = { start = eye, end = eye + (hand - eye) * 2.0, ignore = player, mask = 33570827 }
			TraceLine(trace)
			local text = "kapi yok: el-goz " + (hand - eye).Length() + " onunde " + (trace.fraction < 1.0 && "enthit" in trace && trace.enthit != null ? trace.enthit.GetClassname() + " " + (trace.pos - eye).Length() : "bos")
			foreach (door in NearDoors(hand))
			{
				local point = DoorLocal(door, hand)
				if (point.Length() < 120.0)
					text += " | " + door.GetClassname() + " durum " + NetProps.GetPropInt(door, "m_eDoorState") + " yerel " + point.x + " " + point.y + " " + point.z
			}
			Log(text)
		}

		function CheckDoor(index, before)
		{
			local door = EntIndexToHScript(index)
			if (door != null && door.IsValid() && NetProps.GetPropInt(door, "m_eDoorState") == before)
				Log("kapi #" + index + " yerinden oynamadi")
		}

		function UseDoorAt(player, hand)
		{
			local reached = DoorInReach(player, hand, DoorReach)
			if (reached != null)
			{
				UseDoor(player, reached.door, "kavrandi")
				return
			}
			foreach (door in NearDoors(hand))
			{
				if (door.IsValid() && IsOnDoor(door, DoorLocal(door, hand), DoorGrip))
				{
					UseDoor(player, door, "kavrandi")
					return
				}
			}
			LogDoors(player, hand)
		}

		// Acik kapi bu yonde itilince kapanir mi? side: itenin kapinin hangi yuzunde oldugu
		function ClosesDoor(door, side, distance)
		{
			local index = door.GetEntityIndex()
			if (!(index in ClosedYaw))
				return false
			local turn = ClosedYaw[index] - DoorYaw(door)
			while (turn > 180.0)
				turn -= 360.0
			while (turn < -180.0)
				turn += 360.0
			return distance * side * turn > 0.0
		}

		function Touch(index, x, y, z)
		{
			try { TouchDoor(index, Vector(x, y, z)) }
			catch (error) { Fail("kapi itme", error) }
		}

		function TouchDoor(index, position)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			local last = index in LastTouch ? LastTouch[index] : null
			LastTouch[index] <- { position = position, time = Time() }
			if (last == null || Time() - last.time > 0.3 || (position - last.position).Length() > 40.0)
				return

			// El kapinin yuzune geldi ve ona dogru gidiyor
			local eye = player.EyePosition()
			local reached = DoorInReach(player, position, DoorTouch - 1.0)
			if (reached != null && reached.door.GetClassname() == "prop_door_rotating")
			{
				local side = DoorLocal(reached.door, eye).x < 0.0 ? -1.0 : 1.0
				local before = DoorLocal(reached.door, last.position)
				local now = DoorLocal(reached.door, position)
				if ((before.x - now.x) * side > 0.3)
				{
					local isOpen = NetProps.GetPropInt(reached.door, "m_eDoorState") == 2
					if ((!isOpen || ClosesDoor(reached.door, side, now.y)) && UseDoor(player, reached.door, "itildi"))
						return
				}
			}

			foreach (door in NearDoors(position))
			{
				if (!door.IsValid() || door.GetClassname() != "prop_door_rotating")
					continue
				local before = DoorLocal(door, last.position)
				local now = DoorLocal(door, position)
				local side = before.x < 0.0 ? -1.0 : 1.0
				// Kapiya dogru gidiyor ve degdi ya da icinden gecti
				if ((before.x - now.x) * side < 0.7 || now.x * side > DoorTouch || !IsOnDoor(door, now, 40.0))
					continue
				if (NetProps.GetPropInt(door, "m_eDoorState") == 2 && !ClosesDoor(door, side, now.y))
					continue
				if (UseDoor(player, door, "itildi"))
					return
			}
		}

		// Takim arkadasinin elindeki, sirtindaki ve ustundeki esyalar. Yerleri oyunun esyayi
		// cizdigi baglanti noktalari. Sirttaki silah ile canta neredeyse ayni noktada, ayirt
		// edilebilsin diye silah biraz yukari, canta biraz asagi sayilir.
		TeammateRadius = 13.0
		Taken = null

		function PartPosition(entity, names)
		{
			foreach (name in names)
			{
				local id = entity.LookupAttachment(name)
				if (id > 0)
					return entity.GetAttachmentOrigin(id)
			}
			return null
		}

		function TeammateItems(player)
		{
			local places = [
				[["primary"], 5.0],
				[["pistol"], 0.0],
				[["molotov", "grenade"], 0.0],
				[["medkit"], -6.0],
				[["pills"], 0.0]
			]
			local found = []
			local mate = null
			while ((mate = Entities.FindByClassname(mate, "player")) != null)
			{
				if (Same(mate, player) || !mate.IsSurvivor() || mate.IsDead()
					|| NetProps.GetPropInt(mate, "m_iTeamNum") != NetProps.GetPropInt(player, "m_iTeamNum")
					|| (mate.GetOrigin() - player.GetOrigin()).Length() > 120.0)
					continue
				local active = mate.GetActiveWeapon()
				for (local slot = 1; slot <= 5; slot++)
				{
					local item = InSlot(mate, slot)
					// Yerde yatan kendini tabancasiyla korur
					if (item == null || (slot == 2 && mate.IsIncapacitated()))
						continue
					if (Same(item, active))
					{
						local position = PartPosition(mate, ["weapon_bone", "attach_weapon_bone"])
						if (position == null)
						{
							local bone = mate.LookupBone("ValveBiped.weapon_bone")
							if (bone < 0)
								bone = mate.LookupBone("ValveBiped.Bip01_R_Hand")
							position = bone < 0 ? mate.GetOrigin() + Vector(0, 0, 45) : mate.GetBoneOrigin(bone)
						}
						found.append({ owner = mate, item = item, position = position })
						// Uzun silah namlusundan da tutulabilir
						if (slot == 1)
							found.append({ owner = mate, item = item, position = position + mate.EyeAngles().Forward() * 16.0 })
						continue
					}
					local place = places[slot - 1]
					local name = item.GetClassname()
					local names = name == "weapon_melee" || name == "weapon_chainsaw" ? ["melee", "primary"] : place[0]
					local position = PartPosition(mate, names)
					if (position != null)
						found.append({ owner = mate, item = item, position = position + Vector(0, 0, place[1]) })
				}
			}
			return found
		}

		// Arkadasina biraktirir, alinacak esyayi verir. Cift tabancanin biri onda kalir.
		function TakeFrom(owner, item, player)
		{
			local name = item.GetClassname()
			local wasPair = name == "weapon_pistol" && IsPair(item)
			// Yedek mermi silahta degil tasiyanda durur, o da gelsin
			local type = -1
			local ammo = 0
			if (SlotOf(name) == 1)
			{
				type = NetProps.GetPropInt(item, "m_iPrimaryAmmoType")
				if (type >= 0)
					ammo = NetProps.GetPropIntArray(owner, "m_iAmmo", type)
			}
			local before = LoosePistols()
			owner.DropItem(name)
			if (name == "weapon_pistol")
			{
				item = null
				foreach (index, pistol in LoosePistols())
				{
					if (index in before)
						continue
					if (item == null)
						item = pistol
					else
						pistol.Kill()
				}
				if (wasPair)
					owner.GiveItem("pistol")
			}
			if (item == null || !item.IsValid() || NetProps.GetPropEntity(item, "m_hOwnerEntity") != null)
			{
				Log("arkadastan alinamadi: " + name)
				return null
			}
			item.SetOrigin(player.EyePosition())
			Taken = { owner = owner, item = item, wasPair = wasPair, type = type, ammo = ammo }
			Log("arkadastan alindi: " + name)
			return item
		}

		// Oyun esyayi bana vermediyse (ornegin aynisi zaten bende) sahibine geri doner
		function ReturnTaken()
		{
			if (Taken == null)
				return
			local item = Taken.item
			if (item.IsValid() && NetProps.GetPropEntity(item, "m_hOwnerEntity") == null && Taken.owner.IsValid())
			{
				Log("sahibine geri verildi: " + item.GetClassname())
				DoEntFire("!self", "Use", "", 0, Taken.owner, item)
			}
			else if (item.IsValid() && Taken.type >= 0)
			{
				local player = GetListenServerHost()
				local mine = NetProps.GetPropIntArray(player, "m_iAmmo", Taken.type)
				if (Same(NetProps.GetPropEntity(item, "m_hOwnerEntity"), player) && mine < Taken.ammo)
					NetProps.SetPropIntArray(player, "m_iAmmo", Taken.ammo, Taken.type)
				Log("yedek mermi: bende " + mine + ", onda " + Taken.ammo)
			}
			Taken = null
		}

		function BandageSound()
		{
			local player = GetListenServerHost()
			if (player != null)
				EmitSoundOn("Player.BandagingWounds", player)
		}

		// Sargi elle sarildi. Iyilestirmeyi yine oyun yapar, sadece beklemeden.
		HealTime = null
		function QuickHeal()
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			if (HealTime == null)
				HealTime = Convars.GetFloat("first_aid_kit_use_duration")
			Convars.SetValue("first_aid_kit_use_duration", 0.1)
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.HealDone()", 1.5, player, player)
			Log("sargi bitti, can " + player.GetHealth())
		}

		function HealDone()
		{
			if (HealTime == null)
				return
			Convars.SetValue("first_aid_kit_use_duration", HealTime)
			HealTime = null
			local player = GetListenServerHost()
			Log("iyilesme sonrasi can " + (player == null ? "?" : player.GetHealth()))
		}

		// Yakilmis molotof, kurulmus boru bombasi: oyun kendi hiziyla bakilan yone atar. Atilan
		// sey ortaya cikinca elin oldugu yere ve elin hizina getirilir.
		Projectiles = ["molotov_projectile", "pipe_bomb_projectile", "vomitjar_projectile"]
		Flying = null

		function FindProjectiles()
		{
			local found = {}
			foreach (name in Projectiles)
			{
				local entity = null
				while ((entity = Entities.FindByClassname(entity, name)) != null)
					found[entity.GetEntityIndex()] <- entity
			}
			return found
		}

		function ThrowPrimed(x, y, z, vx, vy, vz)
		{
			local player = GetListenServerHost()
			if (player == null)
				return
			Flying = { position = Vector(x, y, z), velocity = Vector(vx, vy, vz), before = FindProjectiles(), until = Time() + 1.2, start = Time() }
			CheckFlying()
		}

		function CheckFlying()
		{
			local player = GetListenServerHost()
			if (player == null || Flying == null)
				return
			foreach (index, entity in FindProjectiles())
			{
				if (index in Flying.before)
					continue
				entity.SetOrigin(IsBlocked(player, Flying.position) ? player.EyePosition() : Flying.position)
				SetSpeed(entity, Flying.velocity)
				Log("atildi: " + entity.GetClassname() + " hiz " + Flying.velocity.Length().tointeger() + " gecikme " + (Time() - Flying.start))
				Flying = null
				return
			}
			if (Time() > Flying.until)
			{
				Log("atilan sey bulunamadi")
				Flying = null
				return
			}
			// Birakinca hemen ciksin
			local item = InSlot(player, 3)
			if (item != null && NetProps.GetPropFloat(item, "m_fThrowTime") > Time())
				NetProps.SetPropFloat(item, "m_fThrowTime", Time())
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.CheckFlying()", 0.01, player, player)
		}

		// Aynisi zaten bendeyse oyun ikinci cantayi, hapi, bombayi vermez. Secilirse yanindaki
		// silah da alinamaz.
		function IsUseless(player, name, keep)
		{
			local slot = SlotOf(name)
			if (slot < 3 || slot == keep)
				return false
			local mine = InSlot(player, slot)
			return mine != null && mine.GetClassname() == name
		}

		// Elin esyaya uzakligi. Silahin baslangic noktasi kabzasindadir, oysa namlusundan da
		// tutulur: govdesinin ortasindan gecen cizgiye bakilir.
		function ItemDistance(entity, hand)
		{
			local place = entity.GetOrigin()
			try
			{
				local mins = NetProps.GetPropVector(entity, "m_Collision.m_vecMins")
				local maxs = NetProps.GetPropVector(entity, "m_Collision.m_vecMaxs")
				local size = maxs - mins
				if (size.Length() > 4.0 && size.Length() < 90.0)
				{
					local angles = entity.GetAngles()
					local forward = angles.Forward(), up = angles.Up()
					// Esyalarin yani ortadadir, sadece one ve yukari kayiktir
					place = place + forward * ((mins.x + maxs.x) * 0.5) + up * ((mins.z + maxs.z) * 0.5)
					local axis = forward, half = size.x * 0.5
					if (size.y > size.x && size.y > size.z)
					{
						axis = angles.Left()
						half = size.y * 0.5
					}
					else if (size.z > size.x)
					{
						axis = up
						half = size.z * 0.5
					}
					half = half > 3.0 ? half - 3.0 : 0.0
					local offset = hand - place
					local along = offset.x * axis.x + offset.y * axis.y + offset.z * axis.z
					along = along < -half ? -half : along > half ? half : along
					place = place + axis * along
				}
			}
			catch (error) { Fail("esya boyu", error) }
			return UnderHand(place - hand)
		}

		// Elin tam altindaki kastedilir. Yere kadar uzanilamayabilir (sandalyede oturunca), o yuzden
		// asagisi serbest, yanlari dar. Uygun degilse cok buyuk doner.
		SideReach = 10.0
		function UnderHand(offset)
		{
			local side = sqrt(offset.x * offset.x + offset.y * offset.y)
			if (offset.Length() <= SideReach)
				return offset.Length() * 0.8
			if (side > SideReach || offset.z > 8.0 || offset.z < -44.0)
				return 1000.0
			return side + (offset.z < 0.0 ? -offset.z : offset.z) * 0.12
		}

		// keep: oburu elde duran esyanin yuvasi (1-5), yoksa 0. Yeni esya onun yerini alirsa
		// eskisi yere dusmez, saklanir.
		// worn: envanterdeki uzun silah govdedeyse yeri, yoksa -1
		// reach: el hala gidiyorsa sadece dibindeki alinir, yoldakiler degil
		function Grab(x, y, z, keep, worn = -1, reach = 1000.0)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated() || Time() < BusyUntil)
				return

			local hand = Vector(x, y, z)
			local best = null
			local bestDistance = 99999.0
			local entity = null
			local second = 99999.0
			while ((entity = Entities.FindInSphere(entity, hand, 60.0)) != null)
			{
				if (!IsItem(entity) || IsUseless(player, ItemName(entity), keep))
					continue
				local distance = ItemDistance(entity, hand)
				if (distance > 100.0)
					continue
				if (distance >= bestDistance)
					second = distance < second ? distance : second
				else
				{
					second = bestDistance
					best = entity
					bestDistance = distance
				}
			}
			local owner = null
			foreach (carried in TeammateItems(player))
			{
				local name = carried.item.GetClassname()
				if (IsUseless(player, name, keep))
					continue
				local distance = (carried.position - hand).Length()
				// Uzun silah buyuk, daha uzaktan da tutulur
				if (SlotOf(name) == 1)
					distance = distance > 4.0 ? distance - 4.0 : 0.0
				if (distance < TeammateRadius && distance < bestDistance)
				{
					best = carried.item
					owner = carried.owner
					bestDistance = distance
				}
			}
			if (best != null && bestDistance > reach)
				return
			if (best == null)
			{
				try { UseDoorAt(player, hand) }
				catch (error) { Fail("kapi kavrama", error) }
				return
			}

			BusyUntil = Time() + 0.4
			local bestName = ItemName(best)
			Log("aliniyor: " + best.GetClassname() + " (" + bestName + ") oburu elde yuva " + keep + " uzaklik " + bestDistance + (second < 90000.0 ? " sonraki " + second : ""))
			KeepSlot = keep
			KeepItem = InSlot(player, keep)
			Before = {}
			foreach (slot, item in Inventory(player))
			{
				if (item != null)
					Before[item.GetEntityIndex()] <- true
			}
			// Ikinci tabanca ayni silahin icine girer, yeni esya olarak gorunmez
			if (bestName == "weapon_pistol" || bestName == "weapon_pistol_magnum")
				ForgetPistol(Before, player)
			local isSecondPistol = KeepItem != null && KeepItem.GetClassname() == "weapon_pistol"
				&& bestName == "weapon_pistol"
			if (KeepItem != null && !isSecondPistol && SlotOf(bestName) == keep)
				PutAway(player, keep)
			ParkedPlace = -1
			if (keep != 1 && worn >= 0 && SlotOf(bestName) == 1)
				Park(worn, 0)
			Taken = null
			if (owner != null)
			{
				best = TakeFrom(owner, best, player)
				if (best == null)
				{
					AfterGrab()
					return
				}
			}
			DoEntFire("!self", "Use", "", 0, player, best)
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.AfterGrab()", 0.1, player, player)
		}

		function ForgetPistol(list, player)
		{
			foreach (slot, item in Inventory(player))
			{
				if (item != null && item.GetClassname() == "weapon_pistol" && item.GetEntityIndex() in list)
					delete list[item.GetEntityIndex()]
			}
		}

		// Oburu elde duran esyaya gec. Kilif acma beklemesi olmasin.
		function Switch(slot)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			local items = Inventory(player)
			local key = "slot" + (slot - 1)
			if (!(key in items) || items[key] == null)
				return
			player.SwitchToItem(items[key].GetClassname())
			Ready()
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.Ready()", 0.05, player, player)
		}

		function Ready()
		{
			local player = GetListenServerHost()
			local weapon = player == null ? null : player.GetActiveWeapon()
			if (weapon == null)
				return
			local now = Time()
			if (NetProps.GetPropFloat(player, "m_flNextAttack") > now)
				NetProps.SetPropFloat(player, "m_flNextAttack", now)
			if (NetProps.GetPropFloat(weapon, "m_flNextPrimaryAttack") > now)
				NetProps.SetPropFloat(weapon, "m_flNextPrimaryAttack", now)
		}

		// Yeni alinan esya ele gelsin
		function AfterGrab()
		{
			local player = GetListenServerHost()
			if (player == null)
				return
			ReturnTaken()
			local current = InSlot(player, KeepSlot)
			if (KeepSlot in Stash && current == null)
			{
				// Yenisi alinamadi, eskisi geri gelsin
				KeepItem = null
				Equip(KeepSlot)
				return
			}
			if (ParkedPlace >= 0 && BringBack())
			{
				KeepItem = null
				return
			}
			ParkedPlace = -1
			if (KeepItem != null && KeepItem.IsValid() && !(KeepSlot in Stash) && !Same(current, KeepItem))
			{
				// Turu bastan belli olmayan bir esya eskisinin yerini aldi
				SetHidden(KeepItem, true)
				Stash[KeepSlot] <- { entity = KeepItem, pistols = 0, clip = 0 }
				Log("sonradan saklandi: " + KeepItem.GetClassname())
			}
			KeepItem = null
			foreach (slot, item in Inventory(player))
			{
				if (item != null && !(item.GetEntityIndex() in Before))
				{
					Log("alindi: " + item.GetClassname() + " |" + Describe(player))
					player.SwitchToItem(item.GetClassname())
					return
				}
			}
		}

		// Iki el ayni anda ates ederken oyun sadece etkin silahi atesler. Oburunun mermisini,
		// hasarini, sesini ve alevini bu islev yapar. Degerler oyunun silah dosyalarindan.
		// hasar, mermi, menzil, mesafe carpani, sacilma (derece), sarjor, bos, ses, alev
		Guns = {
			weapon_pistol = [36, 1, 2500, 0.75, 1.5, 15, 10, "Pistol.Fire", "weapon_muzzle_flash_pistol"],
			weapon_pistol_magnum = [80, 1, 3500, 0.75, 1.25, 8, 12, "Magnum.Fire", "weapon_muzzle_flash_pistol"],
			weapon_smg = [20, 1, 2500, 0.84, 1.0, 50, 14, "SMG.Fire", "weapon_muzzle_flash_smg"],
			weapon_smg_silenced = [25, 1, 2200, 0.84, 1.2, 50, 16, "SMG_Silenced.Fire", "weapon_muzzle_flash_smg_silenced"],
			weapon_smg_mp5 = [26, 1, 2500, 0.84, 1.1, 50, 16, "Weapon_MP5Navy.Single", "weapon_muzzle_flash_smg"],
			weapon_rifle = [33, 1, 3000, 0.97, 0.4, 50, 26, "Rifle.Fire", "weapon_muzzle_flash_assaultrifle"],
			weapon_rifle_ak47 = [58, 1, 3000, 0.97, 1.0, 40, 26, "AK47.Fire", "weapon_muzzle_flash_assaultrifle"],
			weapon_rifle_desert = [44, 1, 3000, 0.97, 0.35, 60, 24, "Rifle_Desert.Fire", "weapon_muzzle_flash_assaultrifle"],
			weapon_rifle_sg552 = [33, 1, 3000, 0.97, 0.4, 50, 22, "Weapon_SG552.Single", "weapon_muzzle_flash_assaultrifle"],
			weapon_rifle_m60 = [50, 1, 3000, 0.97, 1.0, 150, 28, "M60.Fire", "weapon_muzzle_flash_assaultrifle"],
			weapon_pumpshotgun = [25, 10, 3000, 0.7, 6.0, 8, 26, "Shotgun.Fire", "weapon_muzzle_flash_shotgun"],
			weapon_shotgun_chrome = [31, 8, 3000, 0.7, 4.0, 8, 26, "Shotgun_Chrome.Fire", "weapon_muzzle_flash_shotgun"],
			weapon_autoshotgun = [23, 11, 3000, 0.7, 6.0, 10, 26, "AutoShotgun.Fire", "weapon_muzzle_flash_autoshotgun"],
			weapon_shotgun_spas = [28, 9, 3000, 0.7, 5.5, 10, 24, "AutoShotgun_Spas.Fire", "weapon_muzzle_flash_autoshotgun"],
			weapon_hunting_rifle = [90, 1, 8192, 1.0, 0.1, 15, 26, "HuntingRifle.Fire", "weapon_muzzle_flash_huntingrifle"],
			weapon_sniper_military = [90, 1, 8192, 1.0, 0.5, 30, 32, "Sniper_Military.Fire", "weapon_muzzle_flash_huntingrifle"],
			weapon_sniper_awp = [115, 1, 8192, 1.0, 0.1, 20, 32, "Weapon_AWP.Single", "weapon_muzzle_flash_huntingrifle"],
			weapon_sniper_scout = [105, 1, 8192, 1.0, 0.1, 15, 34, "Weapon_Scout.Single", "weapon_muzzle_flash_huntingrifle"]
		}
		ReloadTime = 2.3
		Reloads = {} // esya -> doldurmanin bitecegi an
		ReloadSounds = {
			weapon_pistol = ["Pistol.ClipOut", "Pistol.ClipIn"],
			weapon_pistol_magnum = ["Magnum.ClipOut", "Magnum.ClipIn"],
			weapon_smg = ["SMG.ClipOut", "SMG.ClipIn"],
			weapon_smg_silenced = ["SMG_Silenced.ClipOut", "SMG_Silenced.ClipIn"],
			weapon_smg_mp5 = ["Weapon_MP5Navy.Clipout", "Weapon_MP5Navy.Clipin"],
			weapon_rifle = ["Rifle.ClipOut", "Rifle.ClipIn"],
			weapon_rifle_ak47 = ["AK47.ClipOut", "AK47.ClipIn"],
			weapon_rifle_desert = ["Rifle_Desert.ClipOut", "Rifle_Desert.ClipIn"],
			weapon_rifle_sg552 = ["Weapon_SG552.Clipout", "Weapon_SG552.Clipin"],
			weapon_rifle_m60 = ["M60.ClipOut", "M60.ClipIn"],
			weapon_pumpshotgun = ["Shotgun.LoadShell", "Shotgun.LoadShell"],
			weapon_shotgun_chrome = ["Shotgun_Chrome.LoadShell", "Shotgun_Chrome.LoadShell"],
			weapon_autoshotgun = ["AutoShotgun.LoadShell", "AutoShotgun.LoadShell"],
			weapon_shotgun_spas = ["AutoShotgun_Spas.LoadShell", "AutoShotgun_Spas.LoadShell"],
			weapon_hunting_rifle = ["HuntingRifle.ClipOut", "HuntingRifle.ClipIn"],
			weapon_sniper_military = ["Sniper_Military.ClipOut", "Sniper_Military.ClipIn"],
			weapon_sniper_awp = ["Weapon_AWP.Clipout", "Weapon_AWP.Clipin"],
			weapon_sniper_scout = ["Weapon_Scout.Clipout", "Weapon_Scout.Clipin"]
		}

		RackSounds = {
			weapon_pistol = "Pistol.SlideForward",
			weapon_pistol_magnum = "Magnum.SlideForward",
			weapon_pumpshotgun = "Shotgun.Pump",
			weapon_shotgun_chrome = "Shotgun_Chrome.Pump",
			weapon_smg = "SMG.SlideForward",
			weapon_smg_silenced = "SMG_Silenced.SlideForward",
			weapon_smg_mp5 = "Weapon_MP5Navy.Slideback",
			weapon_rifle = "Rifle.SlideForward",
			weapon_rifle_ak47 = "AK47.SlideForward",
			weapon_rifle_desert = "Rifle_Desert.SlideForward",
			weapon_rifle_sg552 = "Weapon_SG552.BoltpullForward",
			weapon_hunting_rifle = "HuntingRifle.BoltForward",
			weapon_sniper_military = "Sniper_Military.BoltForward",
			weapon_sniper_awp = "Weapon_AWP.BoltForward",
			weapon_sniper_scout = "Weapon_Scout.BoltForward"
		}

		// Elle dolum: sarjoru cikarip takmayi mod yapar, burada mermiler sayilir.
		function HeldGun(slot, isStashed)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead())
				return null
			local record = isStashed ? (slot in Stash ? Stash[slot] : null) : { entity = InSlot(player, slot), pistols = 0, clip = 0 }
			if (record == null || (record.pistols == 0 && (record.entity == null || !record.entity.IsValid())))
				return null
			local name = record.pistols > 0 ? "weapon_pistol" : record.entity.GetClassname()
			if (!(name in Guns))
				return null
			local isPair = record.pistols > 0 ? record.pistols > 1 : name == "weapon_pistol" && IsPair(record.entity)
			return {
				player = player, record = record, name = name, isPair = isPair,
				size = Guns[name][5] * (isPair ? 2 : 1),
				clip = record.pistols > 0 ? record.clip : NetProps.GetPropInt(record.entity, "m_iClip1")
			}
		}

		function SetClip(gun, clip)
		{
			if (gun.record.pistols > 0)
				gun.record.clip = clip
			else
				NetProps.SetPropInt(gun.record.entity, "m_iClip1", clip)
		}

		function FillGun(gun, amount)
		{
			if (amount > gun.size - gun.clip)
				amount = gun.size - gun.clip
			if (amount <= 0)
				return
			if (gun.name != "weapon_pistol" && gun.name != "weapon_pistol_magnum")
				amount = TakeAmmo(gun.player, gun.record.entity, amount)
			SetClip(gun, gun.clip + amount)
			Ready()
			Log("dolduruldu: " + gun.name + " " + gun.clip + " + " + amount)
		}

		// Yedegi sinirsiz olanlarda sayilacak bir sey yok
		function IsEndless(name)
		{
			return name == "weapon_pistol" || name == "weapon_pistol_magnum"
		}

		function GiveBack(gun, amount)
		{
			if (amount <= 0 || IsEndless(gun.name))
				return
			local type = NetProps.GetPropInt(gun.record.entity, "m_iPrimaryAmmoType")
			if (type >= 0)
				NetProps.SetPropIntArray(gun.player, "m_iAmmo", NetProps.GetPropIntArray(gun.player, "m_iAmmo", type) + amount, type)
		}

		// Silahtan son cikan sarjordeki mermiler. Yere dusen kaybolur; elde kalan geri
		// takilabilir ya da kemere konabilir.
		OldMagazine = { name = "", bullets = 0 }
		function UseOldMagazine(gun)
		{
			local bullets = OldMagazine.name == gun.name ? OldMagazine.bullets : 0
			OldMagazine = { name = "", bullets = 0 }
			return bullets
		}

		// Kemere geri kondu
		function KeepMagazine(slot, isStashed)
		{
			local gun = HeldGun(slot, isStashed)
			if (gun == null)
				return
			local bullets = UseOldMagazine(gun)
			GiveBack(gun, bullets)
			Log("sarjor kemere kondu: " + gun.name + " " + bullets)
		}

		// Sarjor cikar. Namludaki mermi kalir. Bitler: 1 mermiler sarjorle gider (yoksa yedege
		// doner), 2 sarjor takilmis ama kurma kolu cekilmemisti.
		function EjectMagazine(slot, isStashed, flags)
		{
			local gun = HeldGun(slot, isStashed)
			if (gun == null)
				return
			if ((flags & 2) != 0)
			{
				EmitSoundOn(ReloadSounds[gun.name][0], gun.player)
				return
			}
			local kept = gun.clip < (gun.isPair ? 2 : 1) ? gun.clip : (gun.isPair ? 2 : 1)
			local back = gun.clip - kept
			if (back > 0)
			{
				SetClip(gun, kept)
				if ((flags & 1) == 0)
					GiveBack(gun, back)
			}
			OldMagazine = { name = gun.name, bullets = back > 0 ? back : 0 }
			EmitSoundOn(ReloadSounds[gun.name][0], gun.player)
			Log("sarjor cikti: " + gun.name + " kalan " + kept)
		}

		// Bitler: 1 namluda mermi var, hemen dolar; 2 silahtan cikan eski sarjor geri takildi
		function LoadMagazine(gun, flags)
		{
			if ((flags & 1) == 0)
				return
			if ((flags & 2) == 0 || IsEndless(gun.name))
			{
				FillGun(gun, gun.size)
				return
			}
			local bullets = UseOldMagazine(gun)
			if (bullets > gun.size - gun.clip)
				bullets = gun.size - gun.clip
			SetClip(gun, gun.clip + bullets)
			Ready()
			Log("eski sarjor takildi: " + gun.name + " " + gun.clip + " + " + bullets)
		}

		function InsertMagazine(slot, isStashed, flags)
		{
			local gun = HeldGun(slot, isStashed)
			if (gun == null)
				return
			EmitSoundOn(ReloadSounds[gun.name][1], gun.player)
			LoadMagazine(gun, flags)
		}

		function RackSlide(slot, isStashed, flags)
		{
			local gun = HeldGun(slot, isStashed)
			if (gun == null)
				return
			if (gun.name in RackSounds)
				EmitSoundOn(RackSounds[gun.name], gun.player)
			// 4: namludaki mermi disari atildi
			if ((flags & 4) != 0 && gun.clip > 0)
			{
				SetClip(gun, gun.clip - 1)
				Log("mermi atildi: " + gun.name + " kalan " + (gun.clip - 1))
				return
			}
			LoadMagazine(gun, flags)
		}

		function InsertShell(slot, isStashed)
		{
			local gun = HeldGun(slot, isStashed)
			if (gun == null || gun.clip >= gun.size)
				return
			EmitSoundOn(ReloadSounds[gun.name][1], gun.player)
			FillGun(gun, 1)
		}

		function PlayReload(player, name)
		{
			if (!(name in ReloadSounds))
				return
			foreach (i, sound in ReloadSounds[name])
				DoEntFire("!self", "RunScriptCode", "EmitSoundOn(\"" + sound + "\", self)", 0.12 * ReloadTime + i * 0.58 * ReloadTime, player, player)
		}

		// Silahin yedek mermisi var mi? Tabancaninki sinirsiz.
		function HasReserve(player, item, name)
		{
			if (name == "weapon_pistol" || name == "weapon_pistol_magnum")
				return true
			local type = NetProps.GetPropInt(item, "m_iPrimaryAmmoType")
			return type >= 0 && NetProps.GetPropIntArray(player, "m_iAmmo", type) > 0
		}

		function ShowEffect(name, position, angles)
		{
			local effect = SpawnEntityFromTable("info_particle_system", { origin = position, angles = angles, effect_name = name, start_active = "0" })
			if (effect == null)
				return
			DoEntFire("!self", "Start", "", 0, null, effect)
			DoEntFire("!self", "Stop", "", 0.1, null, effect)
			DoEntFire("!self", "Kill", "", 0.6, null, effect)
		}

		// Silah sesleri uzaktan az duyulur, o yuzden kulagin dibinden calinir. Oyuncunun
		// kendisinden calinsa etkin silahin sesini keserdi.
		Speaker = null
		function PlayGunSound(player, sound)
		{
			local position = player.EyePosition()
			if (Speaker == null || !Speaker.IsValid())
				Speaker = SpawnEntityFromTable("info_particle_system", { origin = position, effect_name = "weapon_muzzle_flash_pistol", start_active = "0" })
			if (Speaker == null)
				return
			Speaker.SetOrigin(position)
			EmitSoundOn(sound, Speaker)
		}

		// Yedek mermiden doldurur, doldurulan sayiyi verir. Tabancanin mermisi sinirsiz.
		function TakeAmmo(player, item, amount)
		{
			local type = NetProps.GetPropInt(item, "m_iPrimaryAmmoType")
			if (type < 0)
				return 0
			local reserve = NetProps.GetPropIntArray(player, "m_iAmmo", type)
			local taken = reserve < amount ? reserve : amount
			if (taken > 0)
				NetProps.SetPropIntArray(player, "m_iAmmo", reserve - taken, type)
			return taken
		}

		ShotLogs = 60

		// Merminin ilk carptigi duvar ya da esya. Oyuncunun uzerindeki gorunmez parcalar ve
		// eklentilerin ekledigi modeller sayilmaz.
		function WallHit(player, start, direction, range)
		{
			local result = { distance = range, entity = null, note = "" }
			local skipped = 0.0
			for (local i = 0; i < 2; i++)
			{
				local trace = { start = start + direction * skipped, end = start + direction * range, ignore = player, mask = 16387 }
				TraceLine(trace)
				if (trace.fraction >= 1.0)
					return result
				local distance = skipped + trace.fraction * (range - skipped)
				local entity = "enthit" in trace ? trace.enthit : null
				local kind = entity == null ? "?" : entity.GetClassname()
				result.note += kind + "@" + distance.tointeger() + " "
				if (kind != "worldspawn" && distance < 80.0 && i == 0)
				{
					skipped = 80.0
					continue
				}
				result.distance = distance
				result.entity = kind == "worldspawn" || kind == "?" || kind == "player" ? null : entity
				return result
			}
			return result
		}

		// Vurulabilecek canlilar: ayaklarinin yeri, boyu ve kalinligiyla
		function LivingTargets()
		{
			local found = []
			local entity = null
			foreach (kind in ["infected", "witch", "player"])
			{
				entity = null
				while ((entity = Entities.FindByClassname(entity, kind)) != null)
				{
					if (NetProps.GetPropInt(entity, "m_lifeState") > 0)
						continue
					local height = 70.0
					local width = 14.0
					if (kind == "player")
					{
						if (entity.IsSurvivor() || entity.IsDead() || entity.IsGhost())
							continue
						local type = entity.GetZombieType()
						if (type == 8) // tank
						{
							height = 80.0
							width = 30.0
						}
						else if (type == 2 || type == 6) // boomer, charger
							width = 22.0
						else if (type == 5) // jockey
							height = 45.0
					}
					found.append({ entity = entity, origin = entity.GetOrigin(), height = height, width = width, head = kind == "infected" })
				}
			}
			return found
		}

		// Isinin dik duran bir silindire girdigi uzaklik, girmiyorsa -1
		function HitDistance(target, start, direction)
		{
			local dx = target.origin.x - start.x
			local dy = target.origin.y - start.y
			local low = target.origin.z - 2.0 - start.z
			local high = low + target.height + 4.0
			local flat = direction.x * direction.x + direction.y * direction.y

			// En yakin gectigi yer, ama boyunun disina cikmadan
			local at = flat > 0.0001 ? (dx * direction.x + dy * direction.y) / flat : 0.0
			if (direction.z > 0.0001 || direction.z < -0.0001)
			{
				local a = low / direction.z
				local b = high / direction.z
				if (a > b)
				{
					local c = a
					a = b
					b = c
				}
				if (at < a)
					at = a
				if (at > b)
					at = b
			}
			else if (low > 0.0 || high < 0.0)
				return -1.0
			if (at < 0.0)
				return -1.0

			local x = dx - direction.x * at
			local y = dy - direction.y * at
			local width = target.width
			if (target.head && direction.z * at - low > 58.0)
				width = 8.0 // kafa govdeden ince
			return x * x + y * y <= width * width ? at : -1.0
		}

		// isReal: mermiyi mod oyunun kendi islevine attirir (duvar izi, kan, hasar oradan). Burada
		// sadece sarjor kalir, atisin numarasi da moda onay olarak yazilir.
		// Mod onayi goremezse isReal 0 gelir ve hasari da bu islev verir.
		// Ikinci bit: elle dolum acik, burada dolum yapilmaz.
		function Shoot(slot, isStashed, flags, id, x, y, z, mx, my, mz, dx, dy, dz)
		{
			local isReal = (flags & 1) != 0
			local isManual = (flags & 2) != 0
			if (isReal)
				Convars.SetValue("ent_debugkeys", -id) // ulasti ama henuz ates yok
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			local record = isStashed ? (slot in Stash ? Stash[slot] : null) : { entity = InSlot(player, slot), pistols = 0, clip = 0 }
			if (record == null || (record.pistols == 0 && (record.entity == null || !record.entity.IsValid())))
				return
			local item = record.entity
			local name = record.pistols > 0 ? "weapon_pistol" : item.GetClassname()
			if (!(name in Guns))
				return
			local gun = Guns[name]

			local clip = record.pistols > 0 ? record.clip : NetProps.GetPropInt(item, "m_iClip1")
			// Ayni yuvadan iki silah olabilir, dolum yuvaya degil silaha ait
			local key = record.pistols > 0 ? "tabanca" : item.GetEntityIndex()
			if (isManual && key in Reloads)
				delete Reloads[key]
			if (key in Reloads)
			{
				if (Time() < Reloads[key])
					return
				delete Reloads[key]
				if (name == "weapon_pistol" || name == "weapon_pistol_magnum")
					clip = gun[5] * (record.pistols > 1 ? 2 : 1)
				else
					clip += TakeAmmo(player, item, gun[5] - clip)
			}
			if (clip <= 0)
			{
				EmitSoundOn("Default.ClipEmpty_Rifle", player)
				if (!isManual && HasReserve(player, item, name))
				{
					Reloads[key] <- Time() + ReloadTime
					PlayReload(player, name)
					// Mod o eldeki silahi doldurur gibi gosterir
					if (isReal)
						Convars.SetValue("ent_debugkeys", -id - 40000)
					local active = player.GetActiveWeapon()
					Log("sarjor bitti: " + name + " oburu " + (active == null ? "yok" : active.GetClassname() + " mermi " + NetProps.GetPropInt(active, "m_iClip1")))
				}
				return
			}
			--clip
			if (record.pistols > 0)
				record.clip = clip
			else
				NetProps.SetPropInt(item, "m_iClip1", clip)

			local forward = Vector(dx, dy, dz)
			if (isReal)
			{
				Convars.SetValue("ent_debugkeys", id)
				if (ShotLogs-- > 0)
					Log("atis: " + name + " numara " + id + " mermi " + clip)
				return
			}

			PlayGunSound(player, gun[7])
			local pitch = -asin(dz) * 57.29578
			local yaw = atan2(dy, dx) * 57.29578
			ShowEffect(gun[8], Vector(mx, my, mz) + forward * 2.0, pitch + " " + yaw + " 0")

			local start = Vector(x, y, z)
			local right = forward.Cross(Vector(0, 0, 1))
			right = right.Length() > 0.01 ? right * (1.0 / right.Length()) : Vector(1, 0, 0)
			local up = right.Cross(forward)
			local spread = tan(gun[4] * 0.01745)
			local targets = LivingTargets()
			local damage = {} // ayni hedefe giren sacmalar toplanir
			local shown = 0
			for (local i = 0; i < gun[1]; i++)
			{
				local angle = RandomFloat(0.0, 6.283)
				local radius = spread * sqrt(RandomFloat(0.0, 1.0))
				local direction = forward + right * (cos(angle) * radius) + up * (sin(angle) * radius)
				direction = direction * (1.0 / direction.Length())

				// Duvarlar ve esyalar. Zombileri oyunun bu izi bulmuyor, onlar ayrica hesaplanir.
				local wall = WallHit(player, start, direction, gun[2].tofloat())
				local distance = wall.distance
				local target = wall.entity
				local isLiving = false
				local isHead = false
				foreach (living in targets)
				{
					local found = HitDistance(living, start, direction)
					if (found >= 0.0 && found < distance)
					{
						distance = found
						target = living.entity
						isLiving = true
						isHead = living.head && (start + direction * found).z - living.origin.z > 56.0
					}
				}
				if (target == null)
					continue

				local amount = gun[0] * pow(gun[3], distance / 500.0) * (isHead ? 4.0 : 1.0)
				if (isLiving && shown++ < 3)
					ShowEffect("blood_impact_infected_01", start + direction * distance, "0 0 0")
				local index = target.GetEntityIndex()
				if (index in damage)
					damage[index].amount += amount
				else
					damage[index] <- { target = target, amount = amount }
			}
			if (ShotLogs-- > 0)
			{
				local wall = WallHit(player, start, forward, gun[2].tofloat())
				local text = "atis: " + name + " mermi " + clip + " duvar " + wall.distance.tointeger() + " " + wall.note
				local nearest = null
				local miss = 99999.0
				foreach (living in targets)
				{
					// Isin hedefin gogsune en fazla ne kadar yaklasiyor
					local offset = living.origin + Vector(0, 0, 45) - start
					local along = offset.x * dx + offset.y * dy + offset.z * dz
					local away = (offset - forward * along).Length()
					if (along > 0.0 && away < miss)
					{
						miss = away
						nearest = living.entity.GetClassname() + " uzaklik " + along.tointeger() + " sapma " + away.tointeger()
					}
				}
				text += " | en yakin " + nearest + " | yon " + dx + " " + dy + " " + dz + " |"
				foreach (index, hit in damage)
					text += " " + hit.target.GetClassname() + "#" + index + "=" + hit.amount.tointeger()
				Log(text)
			}
			foreach (hit in damage)
			{
				if (hit.target.IsValid())
				{
					local before = hit.target.GetHealth()
					hit.target.TakeDamage(hit.amount, 2, player) // DMG_BULLET
					if (ShotLogs > 0)
						Log("  can " + before + " -> " + (hit.target.IsValid() ? hit.target.GetHealth() : "yok"))
				}
			}
		}

		// Sadece normal zombiler ("infected"). Ozel enfekteler "player", cadi "witch" sinifindan.
		function Punch(x, y, z)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return

			local hand = Vector(x, y, z)
			local best = null
			local bestDistance = PunchReach
			local entity = null
			while ((entity = Entities.FindByClassnameWithin(entity, "infected", hand, 110.0)) != null)
			{
				if (NetProps.GetPropInt(entity, "m_lifeState") > 0)
					continue
				// Konumu ayaklarinin dibi, el ise govde yuksekliginde
				local offset = entity.GetOrigin() - hand
				if (offset.z > 15.0 || offset.z < -85.0)
					continue
				local distance = sqrt(offset.x * offset.x + offset.y * offset.y)
				if (distance < bestDistance)
				{
					best = entity
					bestDistance = distance
				}
			}
			if (best == null)
				return

			// Duvarin arkasindakine vurulmaz
			if (IsBlocked(player, hand))
				return

			// Ayni numara sonradan baska bir zombiye verilebilir
			local index = best.GetEntityIndex()
			if (!(index in Punched) || !Same(Punched[index].entity, best))
				Punched[index] <- { entity = best, hits = 0 }
			local hits = ++Punched[index].hits

			if (hits >= PunchKillHits || (hits > 1 && RandomInt(1, 100) <= PunchKillChance))
			{
				delete Punched[index]
				best.TakeDamage(1000.0, 128, player) // DMG_CLUB
			}
			else if (hits == 1)
			{
				best.TakeDamage(1.0, 64 | 33554432, player) // DMG_BLAST | DMG_STUMBLE: yere serer
			}
			else
			{
				best.TakeDamage(1.0, 128 | 33554432, player)
			}
		}

		// Hata olursa nedeni kayda gecsin
		function Run(action, ...)
		{
			local arguments = [this]
			foreach (value in vargv)
				arguments.append(value)
			try { action.acall(arguments) }
			catch (error) { Fail(action.getinfos().name, error) }
		}

		// Degen vurus. Neye degdigine mod karar verir. guc: 1 yumruk, 2 tabanca, 3 uzun silah
		Struck = {}
		HitDamage = [0.0, 8.0, 18.0, 35.0] // ozel zombilere
		function Hit(index, power, x, y, z)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			local target = EntIndexToHScript(index)
			if (target == null || !target.IsValid() || IsBlocked(player, Vector(x, y, z)))
				return
			local name = target.GetClassname()
			if (name == "infected")
			{
				if (NetProps.GetPropInt(target, "m_lifeState") > 0)
					return
				if (!(index in Punched) || !Same(Punched[index].entity, target))
					Punched[index] <- { entity = target, hits = 0 }
				Punched[index].hits += 1
				local hits = Punched[index].hits
				local chance = power == 3 ? 45 + hits * 25 : power == 2 ? hits * 30 : (hits > 1 ? PunchKillChance : 0)
				if (hits >= PunchKillHits || RandomInt(1, 100) <= chance)
				{
					delete Punched[index]
					target.TakeDamage(1000.0, 128, player)
				}
				else
				{
					target.TakeDamage(1.0, (hits == 1 ? 64 : 128) | 33554432, player)
				}
				return
			}
			if (name == "witch")
			{
				target.TakeDamage(HitDamage[power], 128, player)
				return
			}
			if (name != "player" || target.IsSurvivor() || target.IsDead())
				return

			target.TakeDamage(HitDamage[power], 128, player)
			if (target.IsDead())
				return
			// Tank ile charger oyunun itmesine de aldirmaz
			local type = target.GetZombieType()
			local last = index in Struck ? Struck[index] : -10.0
			if (type != 6 && type != 8 && Time() - last > 1.0)
			{
				Struck[index] <- Time()
				target.Stagger(player.GetOrigin())
			}
			Log("ozel zombiye vuruldu: tur " + type + " guc " + power + " can " + target.GetHealth())
		}

		// Bogazindan tutulan zombi. Mod elin yerini saniyede 30 kez bildirir.
		Held = {}
		PartNames = [
			"ValveBiped.Bip01_Neck1", "ValveBiped.Bip01_Head1", "ValveBiped.Bip01_Spine1", "ValveBiped.Bip01_Pelvis",
			"ValveBiped.Bip01_L_UpperArm", "ValveBiped.Bip01_R_UpperArm", "ValveBiped.Bip01_L_Hand", "ValveBiped.Bip01_R_Hand",
			"ValveBiped.Bip01_L_Thigh", "ValveBiped.Bip01_R_Thigh", "ValveBiped.Bip01_L_Foot", "ValveBiped.Bip01_R_Foot"
		]
		function Choke(hand, index, part, x, y, z)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			local target = EntIndexToHScript(index)
			if (target == null || !target.IsValid() || target.GetClassname() != "infected" || NetProps.GetPropInt(target, "m_lifeState") > 0)
				return
			local palm = Vector(x, y, z)
			if (!(hand in Held) || !Same(Held[hand].entity, target))
			{
				local bone = -1
				local isStanding = true
				try
				{
					bone = target.LookupBone(PartNames[part])
					isStanding = bone < 0 || target.GetBoneOrigin(bone).z - target.GetOrigin().z > 36.0
				}
				catch (error)
				{
					bone = -1
					Fail("kemik", error)
				}
				Held[hand] <- { entity = target, bone = bone, isStanding = isStanding }
				Log("tutuldu #" + index + " " + PartNames[part] + (isStanding ? "" : " yerde"))
			}
			local record = Held[hand]
			try { HoldFire(player, target) }
			catch (error) { Fail("ates kesme", error) }

			// Tutulan yeri elde kalacak sekilde tasinir. Vurusunu mod keser (dTakeDamage).
			local offset = record.bone < 0 ? Vector(0, 0, 56.0) : target.GetBoneOrigin(record.bone) - target.GetOrigin()
			if (offset.Length() > 90.0)
				offset = Vector(0, 0, 56.0)
			local place = palm - offset
			if (IsBlocked(player, palm))
				return
			local down = { start = Vector(place.x, place.y, palm.z), end = Vector(place.x, place.y, palm.z - 130.0), ignore = target, mask = 16387 }
			TraceLine(down)
			// El kalkarsa ayaklari yerden kesilir
			if (down.fraction < 1.0 && place.z < down.pos.z + 0.5)
				place.z = down.pos.z + 0.5
			target.SetOrigin(place)
			try
			{
				target.SetVelocity(Vector(0, 0, 0))
				local away = palm - player.GetOrigin()
				away.z = 0.0
				if (record.isStanding && away.Length() > 1.0)
					target.SetForwardVector(away * (-1.0 / away.Length()))
			}
			catch (error) { Fail("tutma", error) }
		}

		// Botlar eldeki zombiye ates etmesin: ona dogru bakarken tetikleri kilitlenir.
		// Hasarlarini ayrica mod keser.
		HoldFireUntil = 0.0
		HoldsFire = {}
		IsCheckingFire = false
		function HoldFire(player, target)
		{
			HoldFireUntil = Time() + 0.3
			local place = target.GetOrigin() + Vector(0, 0, 40.0)
			local bot = null
			while (bot = Entities.FindByClassname(bot, "player"))
			{
				if (!bot.IsSurvivor() || !IsPlayerABot(bot) || bot.IsDead())
					continue
				local way = place - bot.EyePosition()
				local distance = way.Length()
				local forward = bot.EyeAngles().Forward()
				local along = way.x * forward.x + way.y * forward.y + way.z * forward.z
				local side = distance * distance - along * along
				LockTrigger(bot, along > 0.0 && side < 34.0 * 34.0)
			}
			if (IsCheckingFire || HoldsFire.len() == 0)
				return
			IsCheckingFire = true
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.CheckFire)", 0.35, player, player)
		}
		function LockTrigger(bot, isLocked)
		{
			local id = bot.GetEntityIndex()
			if (isLocked == (id in HoldsFire))
				return
			// Ates ve iteklemek
			local buttons = NetProps.GetPropInt(bot, "m_afButtonDisabled")
			NetProps.SetPropInt(bot, "m_afButtonDisabled", isLocked ? buttons | 2049 : buttons & ~2049)
			if (isLocked)
				HoldsFire[id] <- bot
			else
				delete HoldsFire[id]
		}
		function CheckFire()
		{
			local player = GetListenServerHost()
			if (Time() < HoldFireUntil && player != null)
			{
				DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.CheckFire)", 0.35, player, player)
				return
			}
			IsCheckingFire = false
			local bots = []
			foreach (id, bot in HoldsFire)
				bots.append(bot)
			foreach (bot in bots)
			{
				if (bot.IsValid())
					LockTrigger(bot, false)
			}
			HoldsFire = {}
		}

		// Agzina boru bombasi sokulan zombi. 6,5 saniye sonra patlar, o zamana kadar oter ve
		// obur zombiler sese gelir.
		Bomb = null
		function Attach(name, values, parent, attachment)
		{
			local entity = SpawnEntityFromTable(name, values)
			if (entity == null)
				return null
			DoEntFire("!self", "SetParent", "!activator", 0, parent, entity)
			if (attachment != null)
				DoEntFire("!self", "SetParentAttachment", attachment, 0.01, parent, entity)
			return entity
		}
		function Mouth(target)
		{
			local place = PartPosition(target, ["Mouth", "mouth", "forward"])
			return place != null ? place : target.GetOrigin() + Vector(0, 0, 58.0)
		}
		function Stuff(index)
		{
			local player = GetListenServerHost()
			local target = EntIndexToHScript(index)
			if (Bomb != null || player == null || target == null || !target.IsValid() || NetProps.GetPropInt(target, "m_lifeState") > 0)
				return
			local item = InSlot(player, 3)
			if (item == null || item.GetClassname() != "weapon_pipe_bomb")
				return
			item.Kill()
			local place = Mouth(target)
			Bomb = { target = target, place = place, end = Time() + 6.5, parts = [], isLoose = false }
			local prop = Attach("prop_dynamic_override", { model = "models/w_models/weapons/w_eq_pipebomb.mdl", solid = 0, origin = place }, target, "Mouth")
			if (prop != null)
			{
				Bomb.parts.append(prop)
				Bomb.parts.append(Attach("info_particle_system", { effect_name = "weapon_pipebomb_fuse", start_active = 1, origin = place }, prop, "fuse"))
				Bomb.parts.append(Attach("info_particle_system", { effect_name = "weapon_pipebomb_blinking_light", start_active = 1, origin = place }, prop, "pipebomb_light"))
			}
			local chase = Attach("info_goal_infected_chase", { origin = place }, target, null)
			if (chase != null)
			{
				DoEntFire("!self", "Enable", "", 0.05, null, chase)
				Bomb.parts.append(chase)
			}
			EmitSoundOn("Zombie.IgniteScream", target)
			Log("agzina bomba: #" + index)
			TickBomb()
			FleeBomb()
		}
		// Bizden kacar. Bakilan yonlerden acik olan ve bizden en uzaga goturen secilir, o yanda baska
		// zombi varsa daha da iyi. Botlar da ona sikmaz.
		function FleeBomb()
		{
			local player = GetListenServerHost()
			if (Bomb == null || player == null || Bomb.isLoose)
				return
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.FleeBomb)", 0.3, player, player)
			local target = Bomb.target
			if (!target.IsValid() || NetProps.GetPropInt(target, "m_lifeState") > 0)
				return
			foreach (held in Held)
			{
				if (Same(held.entity, target))
					return
			}
			HoldFire(player, target)
			local origin = target.GetOrigin()
			local others = []
			local other = null
			while (other = Entities.FindByClassnameWithin(other, "infected", origin, 900.0))
			{
				if (!Same(other, target) && NetProps.GetPropInt(other, "m_lifeState") == 0)
					others.append(other.GetOrigin())
			}
			local best = null
			local bestScore = -100000.0
			for (local i = 0; i < 12; i++)
			{
				local angle = i * 0.5236
				local way = Vector(cos(angle), sin(angle), 0.0)
				local trace = { start = origin + Vector(0, 0, 40.0), end = origin + Vector(0, 0, 40.0) + way * 620.0, ignore = target, mask = 33570827 }
				TraceLine(trace)
				local length = 620.0 * trace.fraction - 30.0
				if (length < 40.0)
					continue
				local place = origin + way * length
				local score = (place - player.GetOrigin()).Length()
				foreach (at in others)
				{
					if ((at - place).Length() < 220.0 && (at - player.GetOrigin()).Length() > 300.0)
						score += 60.0
				}
				if (score > bestScore)
				{
					bestScore = score
					best = place
				}
			}
			if (best != null)
				CommandABot({ cmd = 1, bot = target, pos = best })
		}

		function ClearBomb()
		{
			foreach (part in Bomb.parts)
			{
				if (part != null && part.IsValid())
					part.Kill()
			}
			Bomb.parts = []
		}
		function TickBomb()
		{
			local player = GetListenServerHost()
			if (Bomb == null || player == null)
				return
			local target = Bomb.target
			local isAlive = target.IsValid() && NetProps.GetPropInt(target, "m_lifeState") == 0
			if (isAlive)
				Bomb.place = Mouth(target)
			else if (!Bomb.isLoose)
			{
				// Vuruldu, bomba yere duser ama saymaya devam eder
				Bomb.isLoose = true
				ClearBomb()
				local prop = SpawnEntityFromTable("prop_physics_override", { model = "models/w_models/weapons/w_eq_pipebomb.mdl", origin = Bomb.place, spawnflags = 4 })
				if (prop != null)
					Bomb.parts.append(prop)
			}
			else if (Bomb.parts.len() > 0 && Bomb.parts[0].IsValid())
				Bomb.place = Bomb.parts[0].GetOrigin()
			local left = Bomb.end - Time()
			if (left <= 0.0)
			{
				Boom(player, Bomb.place)
				return
			}
			EmitSoundOn("PipeBomb.TimerBeep", Bomb.parts.len() > 0 && Bomb.parts[0] != null && Bomb.parts[0].IsValid() ? Bomb.parts[0] : player)
			local wait = left * 0.13
			wait = wait < 0.1 ? 0.1 : wait > 0.75 ? 0.75 : wait
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.TickBomb)", wait < left ? wait : left, player, player)
		}
		function Boom(player, place)
		{
			ClearBomb()
			Bomb = null
			local effect = SpawnEntityFromTable("info_particle_system", { effect_name = "weapon_pipebomb", start_active = 1, origin = place })
			if (effect != null)
			{
				EmitSoundOn("BaseGrenade.Explode", effect)
				DoEntFire("!self", "Kill", "", 3.0, null, effect)
			}
			try { ScreenShake(place, 14.0, 90.0, 1.0, 900.0, 0, true) }
			catch (error) { Fail("sarsinti", error) }
			local count = 0
			foreach (name in ["infected", "witch", "player"])
			{
				local list = []
				local other = null
				while (other = Entities.FindByClassnameWithin(other, name, place, 330.0))
					list.append(other)
				foreach (other in list)
				{
					if (!other.IsValid() || NetProps.GetPropInt(other, "m_lifeState") > 0)
						continue
					local distance = (other.GetOrigin() + Vector(0, 0, 36.0) - place).Length()
					if (name == "player" && other.IsSurvivor())
					{
						// Yaninda duran oyuncunun biraz cani gider, dusmez
						if (Same(other, player) && distance < 110.0 && player.GetHealth() > 25)
							player.TakeDamage(12.0, 64, player)
						continue
					}
					count++
					other.TakeDamage(name == "infected" ? 1000.0 : 500.0 * (1.2 - distance / 330.0), 64, player)
				}
			}
			Log("canli bomba patladi, vurulan " + count)
		}

		// Ustune benzin dokulmus zombi ates aldi
		function Ignite(index)
		{
			local player = GetListenServerHost()
			local target = EntIndexToHScript(index)
			if (player == null || target == null || !target.IsValid() || NetProps.GetPropInt(target, "m_lifeState") > 0)
				return
			local name = target.GetClassname()
			if (name == "infected")
				EmitSoundOn("Zombie.IgniteScream", target)
			// Yanma hasari, oyun kendi yakar
			target.TakeDamage(name == "infected" ? 12.0 : 60.0, 8, player)
			DoEntFire("!self", "Ignite", "", 0, player, target)
			Log("benzinli yandi: " + name + " can " + target.GetHealth())
		}

		// Cesetten koparilan kol. Elde durusunu mod cizer, burada sadece var olur.
		Arms = {}
		function TakeArm(hand, isLeft, x, y, z)
		{
			local player = GetListenServerHost()
			if (player == null)
				return
			if (hand in Arms && Arms[hand].prop.IsValid())
				Arms[hand].prop.Kill()
			local model = isLeft ? "models/infected/limbs/limb_male_larm01.mdl" : "models/infected/limbs/limb_male_rarm01.mdl"
			try { PrecacheModel(model) }
			catch (error) { Fail("kol modeli", error) }
			local prop = Attach("prop_dynamic_override", { model = model, solid = 0, origin = player.EyePosition() - Vector(0, 0, 16.0) }, player, null)
			if (prop == null)
			{
				Log("kol olusmadi")
				return
			}
			Arms[hand] <- { prop = prop, model = model }
			EmitSoundOn("Zombie.BulletImpact", prop)
			local down = { start = Vector(x, y, z + 6.0), end = Vector(x, y, z - 60.0), ignore = player, mask = 16387 }
			TraceLine(down)
			if (down.fraction < 1.0)
			{
				for (local i = 0; i < 3; i++)
					BloodDrop(x + RandomInt(-14, 14), y + RandomInt(-14, 14), down.pos.z)
			}
			Log("kol koptu: " + model)
		}
		function DropArm(hand, x, y, z, pitch, yaw, roll, vx, vy, vz)
		{
			if (!(hand in Arms))
				return
			local arm = Arms[hand]
			delete Arms[hand]
			if (arm.prop.IsValid())
				arm.prop.Kill()
			local prop = SpawnEntityFromTable("prop_physics_override", { model = arm.model, origin = Vector(x, y, z), angles = Vector(pitch, yaw, roll), spawnflags = 4 })
			if (prop == null)
				return
			prop.ApplyAbsVelocityImpulse(Vector(vx, vy, vz) * 1.5)
			// Ortalik kollarla dolmasin
			DoEntFire("!self", "Kill", "", 60.0, null, prop)
			if (Vector(vx, vy, vz).Length() > 100.0)
			{
				FlyingThings.append({ entity = prop, until = Time() + 1.6, hit = {} })
				if (FlyingThings.len() == 1)
					CheckThings()
			}
		}

		function LetGo(hand, vx, vy, vz)
		{
			if (!(hand in Held))
				return
			local target = Held[hand].entity
			delete Held[hand]
			local player = GetListenServerHost()
			local push = Vector(vx, vy, vz)
			if (player == null || !target.IsValid() || NetProps.GetPropInt(target, "m_lifeState") > 0)
				return
			// Itilerek birakilan yere serilir
			if (push.Length() > 45.0)
				target.TakeDamage(1.0, 64 | 33554432, player)
			Log("birakildi, itme " + push.Length().tointeger())
		}

		// Kafasi duvara ya da baska bir zombinin kafasina vuruldu. Gucluyse patlar.
		function Smash(index, isDeadly, x, y, z)
		{
			local player = GetListenServerHost()
			local target = EntIndexToHScript(index)
			if (player == null || target == null || !target.IsValid() || target.GetClassname() != "infected" || NetProps.GetPropInt(target, "m_lifeState") > 0)
				return
			local effect = SpawnEntityFromTable("info_particle_system", { effect_name = isDeadly ? "blood_impact_headshot_01" : "blood_impact_infected_01", start_active = 1, origin = Vector(x, y, z) })
			if (effect != null)
				DoEntFire("!self", "Kill", "", 1.5, null, effect)
			EmitSoundOn("Zombie.BulletImpact", target)
			if (isDeadly)
				target.TakeDamage(1000.0, 128, player)
			else
				EmitSoundOn("Zombie.Shoved", target)
			Log("kafasi carpti #" + index + (isDeadly ? " patladi" : ""))
		}

		// Yerdeki ya da kenardan sarkan arkadas elinden tutulup kaldirildi
		function PullUp(index)
		{
			local player = GetListenServerHost()
			local mate = EntIndexToHScript(index)
			if (player == null || player.IsDead() || player.IsIncapacitated() || mate == null || !mate.IsValid()
				|| mate.GetClassname() != "player" || mate.IsDead() || !(mate.IsIncapacitated() || mate.IsHangingFromLedge()))
				return
			if (mate.IsDominatedBySpecialInfected())
			{
				Log("kaldirilamaz, ustunde zombi var")
				return
			}
			mate.ReviveFromIncap()
			Log("kaldirildi, can " + mate.GetHealth() + " hala yerde " + mate.IsIncapacitated())
		}

		// Arkadasin yarasi elle sarildi
		function HealMate(index)
		{
			local player = GetListenServerHost()
			local mate = EntIndexToHScript(index)
			if (player == null || mate == null || !mate.IsValid() || mate.GetClassname() != "player" || mate.IsDead() || mate.IsIncapacitated())
				return
			local kit = InSlot(player, 4)
			if (kit == null || kit.GetClassname() != "weapon_first_aid_kit")
			{
				Log("sarildi ama canta yok")
				return
			}
			player.DropItem("weapon_first_aid_kit")
			if (kit.IsValid())
				kit.Kill()
			local health = mate.GetHealth()
			if (health < 100)
				mate.SetHealth(health + ((100 - health) * 0.8).tointeger())
			mate.SetHealthBuffer(0.0)
			mate.SetReviveCount(0)
			foreach (name in ["m_isGoingToDie", "m_bIsOnThirdStrike"])
			{
				try { NetProps.SetPropInt(mate, name, 0) }
				catch (error) { Fail(name, error) }
			}
			EmitSoundOn("Player.BandagingWounds", mate)
			Log("arkadas sarildi: can " + health + " -> " + mate.GetHealth())
		}

		// Ustune atlayan zombiden kollarini sallayarak kurtulma
		Effort = 0
		EffortTime = 0.0
		EffortNeeded = 14
		function Struggle()
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead())
				return
			local attacker = player.GetSpecialInfectedDominatingMe()
			if (attacker == null)
			{
				Effort = 0
				return
			}
			if (Time() - EffortTime > 1.5)
				Effort = 0
			EffortTime = Time()
			if (++Effort < EffortNeeded)
				return
			Effort = 0
			Log("silkelendi: tur " + attacker.GetZombieType())
			attacker.Stagger(player.GetOrigin())
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.CheckStruggle()", 0.3, player, player)
		}

		function CheckStruggle()
		{
			local player = GetListenServerHost()
			local attacker = player == null ? null : player.GetSpecialInfectedDominatingMe()
			if (attacker == null)
			{
				Log("kurtuldu")
				return
			}
			// Charger sendelemez, ama cani yanar
			attacker.TakeDamage(120.0, 128, player)
			Log("hala tutuyor, can " + attacker.GetHealth())
		}

		// Esyayi arkadasinin yaninda yavasca birakinca o alir. Sadece yeri bossa.
		Given = null
		function GiveTo(player, item, name, position)
		{
			local slot = SlotOf(name)
			if (slot < 3)
				return false
			local best = null
			local bestDistance = 26.0
			local mate = null
			while ((mate = Entities.FindByClassname(mate, "player")) != null)
			{
				if (Same(mate, player) || !mate.IsSurvivor() || mate.IsDead() || mate.IsIncapacitated()
					|| NetProps.GetPropInt(mate, "m_iTeamNum") != NetProps.GetPropInt(player, "m_iTeamNum"))
					continue
				local offset = position - mate.GetOrigin()
				local distance = sqrt(offset.x * offset.x + offset.y * offset.y)
				if (offset.z < 14.0 || offset.z > 78.0 || distance > bestDistance || InSlot(mate, slot) != null)
					continue
				best = mate
				bestDistance = distance
			}
			if (best == null)
				return false
			item.SetOrigin(best.EyePosition())
			Given = { owner = best, item = item, name = name }
			DoEntFire("!self", "Use", "", 0, best, item)
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.CheckGiven()", 0.25, player, player)
			return true
		}

		function CheckGiven()
		{
			if (Given == null)
				return
			local record = Given
			Given = null
			if (!record.owner.IsValid())
				return
			if (record.item.IsValid() && NetProps.GetPropEntity(record.item, "m_hOwnerEntity") == null)
			{
				// Kullanamadi, dogrudan verilir
				record.item.Kill()
				record.owner.GiveItem(record.name)
				Log("dogrudan verildi: " + record.name)
				return
			}
			Log("elden verildi: " + record.name)
		}

		// Yerdeki yigindan bir sarjorluk mermi. Yedek oyunun sinirini asmaz.
		PileLimits = {
			weapon_smg = 650, weapon_smg_silenced = 650, weapon_smg_mp5 = 650,
			weapon_rifle = 360, weapon_rifle_ak47 = 360, weapon_rifle_desert = 360, weapon_rifle_sg552 = 360,
			weapon_pumpshotgun = 72, weapon_shotgun_chrome = 72, weapon_autoshotgun = 90, weapon_shotgun_spas = 90,
			weapon_hunting_rifle = 150, weapon_sniper_military = 180, weapon_sniper_awp = 180, weapon_sniper_scout = 180
		}
		function TakeFromPile(slot, isStashed)
		{
			local gun = HeldGun(slot, isStashed)
			if (gun == null || !(gun.name in PileLimits))
				return
			local type = NetProps.GetPropInt(gun.record.entity, "m_iPrimaryAmmoType")
			if (type < 0)
				return
			local reserve = NetProps.GetPropIntArray(gun.player, "m_iAmmo", type)
			local amount = gun.name.find("shotgun") != null ? 1 : gun.size
			local limit = PileLimits[gun.name]
			if (reserve + amount > limit)
				amount = limit - reserve
			if (amount > 0)
				NetProps.SetPropIntArray(gun.player, "m_iAmmo", reserve + amount, type)
			EmitSoundOn("BaseCombatCharacter.AmmoPickup", gun.player)
			Log("yigindan alindi: " + gun.name + " +" + amount + ", yedek " + (reserve + (amount > 0 ? amount : 0)))
		}

		// Onde tutulan zombi oyuncunun yerine vurulur
		ShieldLeft = {}
		function Shield(index, hits)
		{
			local target = EntIndexToHScript(index)
			local player = GetListenServerHost()
			if (target == null || player == null || !target.IsValid() || target.GetClassname() != "infected" || NetProps.GetPropInt(target, "m_lifeState") > 0)
				return
			if (!(index in ShieldLeft) || !Same(ShieldLeft[index].entity, target))
				ShieldLeft[index] <- { entity = target, hits = RandomInt(4, 7) }
			ShieldLeft[index].hits -= hits
			if (ShieldLeft[index].hits > 0)
			{
				EmitSoundOn("Zombie.BulletImpact", target)
				return
			}
			delete ShieldLeft[index]
			Log("kalkan zombi oldu")
			target.TakeDamage(1000.0, 128, player)
		}

		// Yaralinin arkasinda kalan damlalar
		function BloodDrop(x, y, z)
		{
			local decal = SpawnEntityFromTable("infodecal", { origin = Vector(x, y, z), texture = "decals/blood" + RandomInt(1, 6), targetname = "l4d2vr_kan" })
			if (decal == null)
				return
			DoEntFire("!self", "Activate", "", 0, null, decal)
			DoEntFire("!self", "Kill", "", 0.2, null, decal)
		}

		// Dokulen benzin
		function Burn(x, y, z, delay)
		{
			local call = "::L4D2VR.Run(::L4D2VR.BurnNow," + x + "," + y + "," + z + ")"
			local player = GetListenServerHost()
			if (player != null)
				DoEntFire("!self", "RunScriptCode", call, delay, player, player)
		}
		function BurnNow(x, y, z)
		{
			DropFire(Vector(x, y, z))
		}

		// Isaretler: 0 dur, 1 gel
		OrderNow = -1
		OrderUntil = 0.0
		OrderPlaces = {}
		function Order(what)
		{
			OrderNow = what
			OrderUntil = Time() + (what == 0 ? 25.0 : 7.0)
			OrderPlaces = {}
			Log(what == 0 ? "botlara dur" : "botlara gel")
			KeepOrder()
		}
		function KeepOrder()
		{
			local player = GetListenServerHost()
			local isOver = player == null || Time() > OrderUntil
			local bot = null
			while (bot = Entities.FindByClassname(bot, "player"))
			{
				if (!bot.IsSurvivor() || !IsPlayerABot(bot) || bot.IsDead() || bot.IsIncapacitated())
					continue
				if (isOver)
				{
					CommandABot({ cmd = 3, bot = bot })
					continue
				}
				local id = bot.GetEntityIndex()
				if (!(id in OrderPlaces))
					OrderPlaces[id] <- bot.GetOrigin()
				CommandABot({ cmd = 1, bot = bot, pos = OrderNow == 0 ? OrderPlaces[id] : player.GetOrigin() })
			}
			if (isOver)
				OrderNow = -1
			else
				DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.KeepOrder)", 1.5, player, player)
		}

		// Haritadaki sise, tugla, sandalye gibi seyler
		ThingReach = 26.0
		ThingNames = ["prop_physics", "prop_physics_multiplayer", "prop_physics_override"]
		ThingSkip = ["cs_office/radio", "gascan", "propane", "oxygen", "firework", "explosive", "barrel", "car", "vehicle", "door", "gib"]
		Things = {}
		ThingOffsets = {}
		ThingGoals = {}
		function IsBig(entity)
		{
			return (NetProps.GetPropVector(entity, "m_Collision.m_vecMaxs") - NetProps.GetPropVector(entity, "m_Collision.m_vecMins")).Length() > 78.0
		}
		FlyingThings = []
		function FindThing(position)
		{
			local best = null
			local nearest = ThingReach
			foreach (name in ThingNames)
			{
				local entity = null
				while (entity = Entities.FindByClassnameWithin(entity, name, position, 60.0))
				{
					local model = entity.GetModelName().tolower()
					local isSkipped = false
					foreach (part in ThingSkip)
						isSkipped = isSkipped || model.find(part) != null
					if (isSkipped)
						continue
					local mins = NetProps.GetPropVector(entity, "m_Collision.m_vecMins")
					local maxs = NetProps.GetPropVector(entity, "m_Collision.m_vecMaxs")
					local size = maxs - mins
					// Dolap, masa: kaldirilmaz ama yerde cekilir
					if (size.Length() > 170.0)
						continue
					// Yanlari dar, asagisi genis: elin altindaki
					local offset = ThingCenter(entity) - position
					local side = sqrt(offset.x * offset.x + offset.y * offset.y) - size.Length() * (size.Length() > 78.0 ? 0.36 : 0.28)
					local half = size.Length() * 0.4
					if (side > 5.0 || offset.z > 10.0 + half || offset.z < -42.0 - half)
						continue
					local distance = (side > 0.0 ? side : 0.0) + fabs(offset.z) * 0.1
					if (distance < nearest)
					{
						nearest = distance
						best = entity
					}
				}
			}
			return best
		}
		function ThingCenter(entity)
		{
			return entity.GetCenter()
		}
		// GetVelocity fizik esyalarinda hep 0 der, gercek hizi bu genel islev bilir
		function ThingSpeed(entity)
		{
			return GetPhysVelocity(entity)
		}
		// Elde donup durmasin
		function CalmThing(entity)
		{
			entity.ApplyLocalAngularVelocityImpulse(GetPhysAngularVelocity(entity) * -0.6)
		}
		function OtherHolds(hand, entity)
		{
			return (1 - hand) in Things && Same(Things[1 - hand], entity)
		}
		// Tutarken oyuncunun govdesine carpip titremesin diye sahibi oyuncu olur
		function FreeThing(entity)
		{
			if (entity == null || !entity.IsValid())
				return
			foreach (held in Things)
			{
				if (Same(held, entity))
					return
			}
			NetProps.SetPropEntity(entity, "m_hOwnerEntity", null)
		}
		function LoseThing(hand)
		{
			local entity = Things[hand]
			delete Things[hand]
			if (hand in ThingGoals)
				delete ThingGoals[hand]
			if (entity.IsValid())
				DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.FreeThing, self)", 0.5, null, entity)
		}
		function TakeThing(hand, x, y, z)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			local position = Vector(x, y, z)
			local entity = FindThing(position)
			if (entity == null || IsBlocked(player, position))
				return
			if (hand in Things)
				LoseThing(hand)
			RemoveBarricade(entity)
			Things[hand] <- entity
			// Kucukler avuca gelir, buyukler tutuldugu yerden tutulur
			local grip = ThingCenter(entity) - position
			local size = (NetProps.GetPropVector(entity, "m_Collision.m_vecMaxs") - NetProps.GetPropVector(entity, "m_Collision.m_vecMins")).Length()
			if (!IsBig(entity))
			{
				local limit = size < 30.0 ? 0.0 : size * 0.35
				if (grip.Length() > limit)
					grip = grip * (limit / grip.Length())
			}
			ThingOffsets[hand] <- grip
			NetProps.SetPropEntity(entity, "m_hOwnerEntity", player)
			DoEntFire("!self", "EnableMotion", "", 0, null, entity)
			DoEntFire("!self", "Wake", "", 0, null, entity)
			Log("esya alindi: " + entity.GetModelName() + " boy " + size.tointeger() + (OtherHolds(hand, entity) ? " iki elle" : ""))
			MoveThing(hand, x, y, z)
		}
		function MoveThing(hand, x, y, z)
		{
			if (!(hand in Things))
				return
			local entity = Things[hand]
			if (!entity.IsValid())
			{
				LoseThing(hand)
				return
			}
			local goal = Vector(x, y, z) + ThingOffsets[hand]
			ThingGoals[hand] <- goal
			// Iki elle tutulan sey ellerin ortasinda durur, eller onu birbirinden cekmez
			if (OtherHolds(hand, entity) && (1 - hand) in ThingGoals)
				goal = (goal + ThingGoals[1 - hand]) * 0.5
			local offset = goal - ThingCenter(entity)
			local isBig = IsBig(entity)
			if (isBig)
				offset.z = 0.0
			local way = offset.Length()
			if (way > 90.0)
			{
				Log("esya elden kacti, uzaklik " + way.tointeger())
				LoseThing(hand)
				return
			}
			local speed = ThingSpeed(entity)
			CalmThing(entity)
			if (isBig)
			{
				// Yerde suruklenir
				local wanted = offset * (way * 9.0 > 150.0 ? 150.0 / way : 9.0)
				entity.ApplyAbsVelocityImpulse(Vector(wanted.x - speed.x, wanted.y - speed.y, way > 3.0 && fabs(speed.z) < 6.0 ? 6.0 - speed.z : 0.0))
				return
			}
			local wanted = offset * (way * 14.0 > 520.0 ? 520.0 / way : 14.0)
			// Yer cekimi iki bildirim arasinda bunu alir
			wanted.z += 13.0
			entity.ApplyAbsVelocityImpulse(wanted - speed)
		}
		function ThrowThing(hand, vx, vy, vz)
		{
			if (!(hand in Things))
				return
			local entity = Things[hand]
			local isShared = OtherHolds(hand, entity)
			LoseThing(hand)
			// Obur el hala tutuyor
			if (!entity.IsValid() || isShared)
				return
			local speed = ThingSpeed(entity)
			if (IsBig(entity))
			{
				entity.ApplyAbsVelocityImpulse(Vector(-speed.x, -speed.y, 0.0))
				Barricade(entity)
				return
			}
			local wanted = Vector(vx, vy, vz) * 1.7
			try
			{
				if (wanted.Length() < 260.0 && PutOnHead(entity))
					return
			}
			catch (error) { Fail("sapka", error) }
			if (wanted.Length() < 110.0 && Barricade(entity))
				return
			entity.ApplyAbsVelocityImpulse(wanted - speed)
			if (wanted.Length() < 150.0)
				return
			FlyingThings.append({ entity = entity, until = Time() + 1.6, hit = {} })
			if (FlyingThings.len() == 1)
				CheckThings()
		}
		// Gerili ipe takilan zombi, kostugu yone kapaklanir
		function Trip(index, x, y)
		{
			local player = GetListenServerHost()
			local target = EntIndexToHScript(index)
			if (player == null || target == null || !target.IsValid() || NetProps.GetPropInt(target, "m_lifeState") > 0)
				return
			if (target.GetClassname() == "infected")
			{
				// Sadece yere kapaklanir. Oyunun itme hasari az canliyi oldurebiliyor.
				local health = target.GetHealth()
				target.SetHealth(1000)
				target.TakeDamage(1.0, 64 | 33554432, player)
				if (target.IsValid() && NetProps.GetPropInt(target, "m_lifeState") == 0)
					target.SetHealth(health)
			}
			else if (target.GetClassname() == "player" && !target.IsSurvivor())
				target.Stagger(target.GetOrigin() - Vector(x, y, 0.0) * 50.0)
			Log("ipe takildi: " + target.GetClassname() + " can " + target.GetHealth())
		}

		// Kafaya gecirilebilenler. true: ters cevrilir (kova, tencere)
		HatNames = {
			bucket = true, pot0 = true, pot001 = true, paintcan = true, popcorn_tub = true, claypot = true, metalcan = true,
			cone001 = false, cardboard_box = false, takeoutbox = false, popcorn_box = false, hubcap = false, pizzabox = false
		}
		HatModels = [
			"models/props_junk/metalbucket01a.mdl", "models/props_fortifications/orange_cone001_reference.mdl",
			"models/props_urban/plastic_bucket001.mdl", "models/props_interiors/pot01a.mdl", "models/props_junk/cardboard_box07.mdl"
		]
		Hats = {}
		IsTickingHats = false
		function FaceOf(target)
		{
			return PartPosition(target, ["Mouth", "mouth", "eyes"])
		}
		function PutOnHead(entity)
		{
			local model = entity.GetModelName()
			local name = model.tolower()
			local isFlipped = null
			foreach (part, flips in HatNames)
			{
				if (name.find(part) != null)
					isFlipped = flips
			}
			if (isFlipped == null)
				return false
			local center = ThingCenter(entity)
			local best = null
			local nearest = 19.0
			foreach (kind in ["infected", "player"])
			{
				local other = null
				while (other = Entities.FindByClassnameWithin(other, kind, center, 110.0))
				{
					if (NetProps.GetPropInt(other, "m_lifeState") > 0 || other.GetEntityIndex() in Hats || (kind == "player" && (!other.IsSurvivor() || !IsPlayerABot(other))))
						continue
					local face = FaceOf(other)
					if (face == null)
						continue
					local distance = (face + Vector(0, 0, 6.0) - center).Length()
					if (distance < nearest)
					{
						nearest = distance
						best = other
					}
				}
			}
			if (best == null)
				return false

			local mins = NetProps.GetPropVector(entity, "m_Collision.m_vecMins")
			local maxs = NetProps.GetPropVector(entity, "m_Collision.m_vecMaxs")
			local middle = (mins + maxs) * 0.5
			local wide = maxs.x - mins.x > maxs.y - mins.y ? maxs.x - mins.x : maxs.y - mins.y
			local scale = wide > 17.0 ? 17.0 / wide : 1.0
			local tall = (maxs.z - mins.z) * scale
			// Agzin ek noktasina gore: x yuzun baktigi yon, z yukari. Kova gozleri kapatir, otekiler tepede durur.
			local isZombie = best.GetClassname() == "infected"
			local bottom = isFlipped ? 1.5 : 5.0
			local back = isZombie ? -3.0 : -4.5
			local place = Vector(back, 0, bottom + tall * 0.5)
			if (isFlipped)
				place = place - Vector(middle.x, -middle.y, -middle.z) * scale
			else
				place = place - middle * scale
			local origin = entity.GetOrigin()
			local prop = Attach("prop_dynamic_override", { model = model, solid = 0, origin = origin }, best, PartPosition(best, ["Mouth"]) != null ? "Mouth" : "mouth")
			if (prop == null)
				return false
			if (scale < 1.0)
				NetProps.SetPropFloat(prop, "m_flModelScale", scale)
			NetProps.SetPropInt(prop, "m_nSkin", NetProps.GetPropInt(entity, "m_nSkin"))
			entity.Kill()
			local code = "self.SetLocalOrigin(Vector(" + place.x + "," + place.y + "," + place.z + ")); self.SetLocalAngles(QAngle(0,0," + (isFlipped ? 180 : 0) + "))"
			DoEntFire("!self", "RunScriptCode", code, 0.03, null, prop)
			Hats[best.GetEntityIndex()] <- { target = best, prop = prop, model = model, isBlind = isZombie && isFlipped, until = Time() + (isZombie ? 60.0 : 90.0), place = origin }
			EmitSoundOn("Zombie.Shoved", best)
			Log("kafasina gecti: " + model + " -> " + best.GetClassname())
			if (!IsTickingHats)
			{
				IsTickingHats = true
				TickHats()
			}
			return true
		}
		// Goremeyen zombi rastgele dolasir. Olunce ya da suresi dolunca sapka duser.
		function TickHats()
		{
			local player = GetListenServerHost()
			local gone = []
			foreach (index, hat in Hats)
			{
				local isAlive = hat.target.IsValid() && NetProps.GetPropInt(hat.target, "m_lifeState") == 0
				if (isAlive)
				{
					local face = FaceOf(hat.target)
					hat.place = face != null ? face + Vector(0, 0, 8.0) : hat.place
				}
				if (!isAlive || Time() > hat.until || player == null)
				{
					gone.append(index)
					continue
				}
				if (!hat.isBlind)
					continue
				local isHeld = false
				foreach (held in Held)
					isHeld = isHeld || Same(held.entity, hat.target)
				if (isHeld)
					continue
				try { CommandABot({ cmd = 1, bot = hat.target, pos = hat.target.GetOrigin() + Vector(RandomInt(-170, 170), RandomInt(-170, 170), 0) }) }
				catch (error) { Fail("kor zombi", error) }
			}
			foreach (index in gone)
			{
				local hat = Hats[index]
				delete Hats[index]
				if (hat.prop.IsValid())
					hat.prop.Kill()
				if (hat.isBlind && hat.target.IsValid() && NetProps.GetPropInt(hat.target, "m_lifeState") == 0)
				{
					try { CommandABot({ cmd = 3, bot = hat.target }) }
					catch (error) { Fail("kor zombi", error) }
				}
				SpawnEntityFromTable("prop_physics_override", { model = hat.model, origin = hat.place, spawnflags = 4 })
			}
			IsTickingHats = Hats.len() > 0 && player != null
			if (IsTickingHats)
				DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.TickHats)", 0.9, player, player)
		}

		// Silahlarin yanina birkac kova, koni, kutu birakir. Bolum basina bir kez.
		HasScattered = false
		function ScatterHats()
		{
			if (HasScattered)
				return
			HasScattered = true
			foreach (model in HatModels)
			{
				try { PrecacheModel(model) }
				catch (error) { Fail("sapka modeli", error) }
			}
			local count = 0
			local used = []
			foreach (name in ["weapon_spawn", "weapon_melee_spawn", "weapon_ammo_spawn", "weapon_pistol_spawn"])
			{
				local entity = null
				while ((entity = Entities.FindByClassname(entity, name)) != null && count < 9)
				{
					local origin = entity.GetOrigin()
					local isNear = false
					foreach (place in used)
						isNear = isNear || (place - origin).Length() < 500.0
					if (isNear)
						continue
					for (local attempt = 0; attempt < 6; attempt++)
					{
						local angle = attempt * 1.05 + count
						local start = origin + Vector(cos(angle) * 34.0, sin(angle) * 34.0, 14.0)
						// Duvarin arkasina ya da bosluga koyma
						local side = { start = origin + Vector(0, 0, 14.0), end = start, mask = 33570827 }
						TraceLine(side)
						if (side.fraction < 1.0)
							continue
						local down = { start = start, end = start - Vector(0, 0, 90.0), mask = 33570827 }
						TraceLine(down)
						if (down.fraction >= 1.0 || down.fraction <= 0.0)
							continue
						SpawnEntityFromTable("prop_physics_override", { model = HatModels[count % HatModels.len()], origin = down.pos + Vector(0, 0, 12.0) })
						used.append(origin)
						count++
						break
					}
				}
			}
			Log("sapkalik esya birakildi: " + count)
		}

		// Bir esyanin yanina, yere ya da masaya koyar
		function PlaceNear(origin, model, radius, first)
		{
			for (local attempt = 0; attempt < 7; attempt++)
			{
				local angle = first + attempt * 0.9
				local start = origin + Vector(cos(angle) * radius, sin(angle) * radius, 16.0)
				local side = { start = origin + Vector(0, 0, 16.0), end = start, mask = 33570827 }
				TraceLine(side)
				if (side.fraction < 1.0)
					continue
				local down = { start = start, end = start - Vector(0, 0, 90.0), mask = 33570827 }
				TraceLine(down)
				if (down.fraction >= 1.0 || down.fraction <= 0.0)
					continue
				return SpawnEntityFromTable("prop_physics_override", { model = model, origin = down.pos + Vector(0, 0, 10.0) })
			}
			return null
		}

		RadioModel = "models/props/cs_office/radio.mdl"
		BottleModels = ["models/props_junk/garbage_glassbottle003a.mdl", "models/props_junk/garbage_glassbottle001a.mdl"]
		HasRadio = false
		// Baslangica en yakin silahin ya da cantanin yanina radyo, birkac yere de sise
		function PlaceRadio()
		{
			local player = GetListenServerHost()
			if (HasRadio || player == null)
				return
			HasRadio = true
			foreach (model in [RadioModel, BottleModels[0], BottleModels[1]])
			{
				try { PrecacheModel(model) }
				catch (error) { Fail("radyo modeli", error) }
			}
			local nearest = null
			local distance = 1500.0
			local places = []
			foreach (name in ["weapon_first_aid_kit_spawn", "weapon_spawn", "weapon_ammo_spawn", "weapon_melee_spawn", "weapon_first_aid_kit", "weapon_pistol_spawn", "weapon_pain_pills_spawn"])
			{
				local entity = null
				while ((entity = Entities.FindByClassname(entity, name)) != null)
				{
					if (NetProps.GetPropEntity(entity, "m_hOwnerEntity") != null)
						continue
					local origin = entity.GetOrigin()
					local way = (origin - player.GetOrigin()).Length()
					if (way < distance)
					{
						distance = way
						nearest = origin
					}
					local isNear = false
					foreach (place in places)
						isNear = isNear || (place - origin).Length() < 450.0
					if (!isNear && places.len() < 8)
						places.append(origin)
				}
			}
			local radio = null
			if (nearest != null)
				radio = PlaceNear(nearest, RadioModel, 30.0, 2.0)
			if (radio == null)
				radio = PlaceNear(player.GetOrigin() + Vector(0, 0, 10.0), RadioModel, 45.0, 0.0)
			local count = 0
			foreach (i, place in places)
			{
				if (PlaceNear(place, BottleModels[i % 2], 24.0, 4.0 + i) != null)
					count++
			}
			Log("radyo " + (radio != null ? "kondu" : "konamadi") + ", sise " + count)
		}

		Radio = null
		RadioLure = null
		function StopLure()
		{
			if (RadioLure != null && RadioLure.IsValid())
				RadioLure.Kill()
			RadioLure = null
		}
		function TakeRadio(index)
		{
			local player = GetListenServerHost()
			local entity = EntIndexToHScript(index)
			if (player == null)
				return
			if (entity != null && entity.IsValid() && entity.GetModelName().tolower().find("cs_office/radio") != null)
				entity.Kill()
			if (Radio != null && Radio.IsValid())
				Radio.Kill()
			StopLure()
			Radio = Attach("prop_dynamic_override", { model = RadioModel, solid = 0, origin = player.EyePosition() - Vector(0, 0, 20.0) }, player, null)
			Log("radyo alindi")
		}
		function DropRadio(x, y, z, yaw, vx, vy, vz)
		{
			local player = GetListenServerHost()
			if (Radio != null && Radio.IsValid())
				Radio.Kill()
			Radio = null
			if (player == null)
				return
			local place = Vector(x, y, z)
			if (IsBlocked(player, place + Vector(0, 0, 10.0)))
				place = player.EyePosition() - Vector(0, 0, 20.0)
			local prop = SpawnEntityFromTable("prop_physics_override", { model = RadioModel, origin = place, angles = Vector(0, yaw, 0) })
			if (prop != null)
				prop.ApplyAbsVelocityImpulse(Vector(vx, vy, vz))
			Log("radyo birakildi")
		}
		// Radyo calarken 2,5 saniyede bir. Yerdeyse zombiler ona kosar, ustumuzdeyse ara sira bize gelirler.
		function RadioNoise(x, y, z, isCarried)
		{
			local player = GetListenServerHost()
			if (player == null)
				return
			local place = Vector(x, y, z)
			if (isCarried)
			{
				StopLure()
				local called = 0
				local other = null
				while ((other = Entities.FindByClassnameWithin(other, "infected", place, 1100.0)) != null && called < 2)
				{
					if (NetProps.GetPropInt(other, "m_lifeState") > 0 || RandomInt(1, 100) > 20)
						continue
					called++
					CommandABot({ cmd = 0, bot = other, target = player })
				}
				return
			}
			if (RadioLure == null || !RadioLure.IsValid())
			{
				RadioLure = SpawnEntityFromTable("info_goal_infected_chase", { origin = place })
				if (RadioLure != null)
					DoEntFire("!self", "Enable", "", 0.05, null, RadioLure)
			}
			else
				RadioLure.SetOrigin(place)
			// Ses kesilince cagri da biter
			LureUntil = Time() + 4.0
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.CheckLure)", 4.1, player, player)
		}
		LureUntil = 0.0
		function CheckLure()
		{
			if (Time() >= LureUntil)
				StopLure()
		}

		// Siseden bir yudum
		function Drink()
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			local health = player.GetHealth()
			if (health < 100)
				player.SetHealth(health + 4 > 100 ? 100 : health + 4)
			EmitSoundOn("PainPills.Use", player)
			Log("icti, can " + player.GetHealth())
		}

		// Yuzune sigara dumani uflendi: once oksurur, sonra kizar
		Coughs = { gambler = 4, producer = 7, coach = 8, mechanic = 4, namvet = 6, teenangst = 6, biker = 7, manager = 5 }
		function Cough(index)
		{
			local mate = EntIndexToHScript(index)
			if (mate == null || !mate.IsValid() || mate.GetClassname() != "player" || !mate.IsSurvivor() || mate.IsDead() || mate.IsIncapacitated())
				return
			local model = mate.GetModelName().tolower()
			foreach (part, count in Coughs)
			{
				if (model.find(part) == null)
					continue
				mate.PlayScene("scenes/" + Voices[part][0] + "/Cough0" + RandomInt(1, count) + ".vcd", 0.0)
				DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.Complain," + index + ")", 2.2, mate, mate)
				Log("oksurdu: " + part)
				break
			}
		}
		function Complain(index)
		{
			local mate = EntIndexToHScript(index)
			if (mate == null || !mate.IsValid() || mate.GetClassname() != "player" || !mate.IsSurvivor() || mate.IsDead())
				return
			local model = mate.GetModelName().tolower()
			foreach (part, lines in SlapLines)
			{
				if (model.find(part) == null)
					continue
				local number = lines[1][RandomInt(0, lines[1].len() - 1)]
				mate.PlayScene("scenes/" + Voices[part][0] + "/" + lines[0] + (number < 10 ? "0" : "") + number + ".vcd", 0.0)
				break
			}
		}

		// Carptigi zombiyi serer, hizliysa oldurur
		function CheckThings()
		{
			local player = GetListenServerHost()
			for (local i = FlyingThings.len() - 1; i >= 0; i--)
			{
				local thing = FlyingThings[i]
				if (player == null || !thing.entity.IsValid() || Time() > thing.until)
				{
					FlyingThings.remove(i)
					continue
				}
				local speed = ThingSpeed(thing.entity).Length()
				if (speed < 140.0)
					continue
				local center = ThingCenter(thing.entity)
				local target = null
				while (target = Entities.FindByClassnameWithin(target, "infected", center - Vector(0, 0, 32.0), 50.0))
				{
					local index = target.GetEntityIndex()
					local offset = center - target.GetOrigin()
					if (index in thing.hit || NetProps.GetPropInt(target, "m_lifeState") > 0 || offset.z < 0.0 || offset.z > 76.0)
						continue
					offset.z = 0.0
					if (offset.Length() > 22.0)
						continue
					thing.hit[index] <- true
					Log("esya carpti, hiz " + speed.tointeger())
					target.TakeDamage(speed > 520.0 ? 1000.0 : 1.0, speed > 520.0 ? 128 : 64 | 33554432, player)
				}
			}
			if (FlyingThings.len() > 0 && player != null)
				DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.CheckThings)", 0.03, player, player)
		}

		// Tetik basili ama silah atmiyor: oyunun "once birak" kilidini acar
		function Unlock()
		{
			local player = GetListenServerHost()
			local gun = player == null ? null : player.GetActiveWeapon()
			if (gun == null)
				return
			local text = "kilit acildi: " + gun.GetClassname()
			foreach (name in ["m_iClip1", "m_isHoldingFireButton", "m_releasedFireButton", "m_bInReload"])
			{
				if (NetProps.HasProp(gun, name))
					text += " " + name + "=" + NetProps.GetPropInt(gun, name)
			}
			local isReady = true
			foreach (entry in [[gun, "m_flNextPrimaryAttack"], [player, "m_flNextAttack"]])
			{
				if (!NetProps.HasProp(entry[0], entry[1]))
					continue
				local wait = NetProps.GetPropFloat(entry[0], entry[1]) - Time()
				text += " " + entry[1] + "=" + wait
				if (wait > 0.0)
					NetProps.SetPropFloat(entry[0], entry[1], Time())
			}
			if (NetProps.HasProp(gun, "m_releasedFireButton"))
				NetProps.SetPropInt(gun, "m_releasedFireButton", 1)
			if (NetProps.HasProp(gun, "m_isHoldingFireButton"))
				NetProps.SetPropInt(gun, "m_isHoldingFireButton", 0)
			if (NetProps.HasProp(gun, "m_bInReload") && NetProps.GetPropInt(gun, "m_bInReload") != 0)
				NetProps.SetPropInt(gun, "m_bInReload", 0)
			Log(text)
		}

		// Sigaranin ucu birine degdi: bagirir, azicik cani gider, ama tutusmaz. Alevi mod cizer.
		Voices = {
			gambler = ["Gambler", 11], producer = ["Producer", 4], coach = ["Coach", 11], mechanic = ["Mechanic", 6],
			namvet = ["NamVet", 9], teenangst = ["TeenGirl", 6], biker = ["Biker", 11], manager = ["Manager", 10]
		}
		Screams = {
			[1] = "SmokerZombie.Pain", [2] = "BoomerZombie.Pain", [3] = "HunterZombie.Pain", [4] = "SpitterZombie.Pain",
			[5] = "JockeyZombie.Pain", [6] = "ChargerZombie.Pain", [8] = "HulkZombie.Pain"
		}
		function Singe(index, isCigar)
		{
			local player = GetListenServerHost()
			local target = EntIndexToHScript(index)
			if (player == null || target == null || !target.IsValid() || NetProps.GetPropInt(target, "m_lifeState") > 0)
				return
			local name = target.GetClassname()
			local damage = isCigar ? 3.0 : 2.0
			if (name == "player" && target.IsSurvivor())
			{
				// Bundan kimse dusmez
				if (!target.IsIncapacitated() && target.GetHealth() > 10)
					target.TakeDamage(damage, 0, target)
				local model = target.GetModelName().tolower()
				foreach (part, voice in Voices)
				{
					if (model.find(part) == null)
						continue
					local number = RandomInt(1, voice[1])
					target.PlayScene("scenes/" + voice[0] + "/HurtMajor" + (number < 10 ? "0" : "") + number + ".vcd", 0.0)
					break
				}
			}
			else
			{
				local sound = name == "witch" ? "WitchZombie.Scream" : name == "infected" ? "Zombie.IgniteScream" : null
				if (name == "player" && target.GetZombieType() in Screams)
					sound = Screams[target.GetZombieType()]
				if (sound != null)
					EmitSoundOn(sound, target)
				target.TakeDamage(damage * 2.0, 0, player)
			}
			Log("sigara degdi: " + name + " can " + target.GetHealth())
		}

		// Tokat: can gitmez, ama kizar. Ucuncude o da vurur. Sadece vurulmakla ilgisi olmayan sozler.
		SlapLines = {
			producer = ["FriendlyFire", [1, 4, 6, 8, 9, 11, 12, 14, 24]],
			mechanic = ["FriendlyFire", [3, 5, 9, 11, 16, 17, 21, 22, 25, 26]],
			coach = ["FriendlyFire", [2, 5, 7, 10, 17, 22, 26, 27]],
			gambler = ["FriendlyFire", [1]],
			biker = ["FriendlyFire", [1, 2, 3]],
			manager = ["FriendlyFire", [1, 2, 6, 10, 13]],
			namvet = ["FriendlyFire", [1, 2, 7]],
			teenangst = ["FriendlyFire", [2, 3, 7, 8, 10, 11, 12, 14, 17, 18, 19, 22, 23, 24]]
		}
		Slapped = {}
		function Slap(index)
		{
			local player = GetListenServerHost()
			local mate = EntIndexToHScript(index)
			if (player == null || mate == null || !mate.IsValid() || mate.GetClassname() != "player" || !mate.IsSurvivor() || mate.IsDead())
				return
			local record = index in Slapped ? Slapped[index] : { count = 0, last = 0.0, talk = 0.0 }
			record.count = Time() - record.last > 10.0 ? 1 : record.count + 1
			record.last = Time()
			Slapped[index] <- record
			local model = mate.GetModelName().tolower()
			foreach (part, lines in SlapLines)
			{
				if (model.find(part) == null || Time() < record.talk)
					continue
				record.talk = Time() + 1.6
				local name = Voices[part][0]
				local number = lines[1][RandomInt(0, lines[1].len() - 1)]
				// Nick'in uygun tek sozu var, arada sadece inler
				if (lines[1].len() < 2 && RandomInt(0, 2) > 0)
				{
					lines = ["HurtMinor", null]
					number = RandomInt(1, 9)
				}
				mate.PlayScene("scenes/" + name + "/" + lines[0] + (number < 10 ? "0" : "") + number + ".vcd", 0.0)
				break
			}
			Log("tokat " + record.count + ": " + model)
			if (record.count < 3 || !IsPlayerABot(mate) || mate.IsIncapacitated())
				return
			record.count = 0
			try
			{
				local way = player.EyePosition() - mate.EyePosition()
				mate.SnapEyeAngles(QAngle(0, atan2(way.y, way.x) * 57.29578, 0))
				NetProps.SetPropInt(mate, "m_afButtonForced", NetProps.GetPropInt(mate, "m_afButtonForced") | 2048)
				DoEntFire("!self", "RunScriptCode", "NetProps.SetPropInt(self, \"m_afButtonForced\", NetProps.GetPropInt(self, \"m_afButtonForced\") & ~2048)", 0.25, null, mate)
			}
			catch (error) { Fail("tokat", error) }
		}

		// Ustu yaniyor. Oldurmez.
		function BurnClothes()
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated() || player.GetHealth() < 8)
				return
			player.TakeDamage(1.0, 0, player)
		}

		// Smoker'in dili: oyuncunun gogsunden smoker'in agzina giden cizgi
		TonguePulls = 0
		TongueTime = 0.0
		function FindSmoker(player)
		{
			if (player == null || player.IsDead())
				return null
			local attacker = player.GetSpecialInfectedDominatingMe()
			return attacker != null && attacker.GetZombieType() == 1 ? attacker : null
		}
		function TongueDistance(player, smoker, point)
		{
			local from = player.EyePosition() - Vector(0, 0, 14.0)
			local line = smoker.EyePosition() - Vector(0, 0, 4.0) - from
			local length = line.Length()
			if (length < 1.0)
				return 0.0
			local offset = point - from
			local along = (offset.x * line.x + offset.y * line.y + offset.z * line.z) / (length * length)
			along = along < 0.0 ? 0.0 : along > 1.0 ? 1.0 : along
			return (offset - line * along).Length()
		}
		function FreeFromTongue(player, smoker, how)
		{
			TonguePulls = 0
			Log("dil " + how)
			EmitSoundOn("Zombie.BulletImpact", player)
			smoker.Stagger(player.GetOrigin())
			DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.CheckTongue)", 0.2, player, player)
		}
		function CheckTongue()
		{
			local player = GetListenServerHost()
			local smoker = FindSmoker(player)
			if (smoker != null)
				smoker.TakeDamage(1000.0, 128, player)
		}
		function CutTongue(x, y, z, tx, ty, tz)
		{
			local player = GetListenServerHost()
			local smoker = FindSmoker(player)
			if (smoker == null)
				return
			local hand = Vector(x, y, z)
			local blade = Vector(tx, ty, tz) - hand
			for (local part = 0.0; part <= 1.0; part += 0.25)
			{
				if (TongueDistance(player, smoker, hand + blade * part) < 13.0)
				{
					FreeFromTongue(player, smoker, "kesildi")
					return
				}
			}
		}
		function PullTongue(x, y, z)
		{
			local player = GetListenServerHost()
			local smoker = FindSmoker(player)
			if (smoker == null || TongueDistance(player, smoker, Vector(x, y, z)) > 20.0)
				return
			if (Time() - TongueTime > 2.5)
				TonguePulls = 0
			TongueTime = Time()
			EmitSoundOn("Zombie.BulletImpact", player)
			if (++TonguePulls >= 3)
				FreeFromTongue(player, smoker, "elle cekildi")
		}

		// Kapinin onundeki esya: kapi durdukca yerinden oynamaz, kapi da daha gec kirilir
		Barricades = []
		BarricadeReach = 74.0
		function IsHeavy(entity)
		{
			return (NetProps.GetPropVector(entity, "m_Collision.m_vecMaxs") - NetProps.GetPropVector(entity, "m_Collision.m_vecMins")).Length() > 60.0
		}
		function FindClosedDoor(position)
		{
			foreach (name in ["prop_door_rotating", "prop_door_rotating_checkpoint"])
			{
				local door = null
				while (door = Entities.FindByClassnameWithin(door, name, position, 130.0))
				{
					if (NetProps.GetPropInt(door, "m_eDoorState") != 0)
						continue
					local offset = DoorLocal(door, position)
					local bounds = DoorBounds(door)
					if (offset.y > bounds.low.y - 16.0 && offset.y < bounds.high.y + 16.0 && fabs(offset.x) < BarricadeReach - 14.0 && fabs(offset.z - (bounds.low.z + bounds.high.z) * 0.5) < 80.0)
						return door
				}
			}
			return null
		}
		function Barricade(entity)
		{
			local door = FindClosedDoor(ThingCenter(entity))
			if (door == null)
				return false
			DoEntFire("!self", "DisableMotion", "", 0.25, null, entity)
			Barricades.append({ entity = entity, door = door, health = door.GetHealth(), keep = IsHeavy(entity) ? 0.65 : 0.35 })
			Log("barikat: " + entity.GetModelName() + " kapi can " + door.GetHealth())
			if (Barricades.len() == 1)
				CheckBarricades()
			return true
		}
		function RemoveBarricade(entity)
		{
			for (local i = Barricades.len() - 1; i >= 0; i--)
			{
				if (Barricades[i].entity == entity)
					Barricades.remove(i)
			}
		}
		function CheckBarricades()
		{
			local player = GetListenServerHost()
			for (local i = Barricades.len() - 1; i >= 0; i--)
			{
				local entry = Barricades[i]
				if (!entry.entity.IsValid())
				{
					Barricades.remove(i)
					continue
				}
				if (!entry.door.IsValid() || NetProps.GetPropInt(entry.door, "m_eDoorState") != 0)
				{
					DoEntFire("!self", "EnableMotion", "", 0, null, entry.entity)
					DoEntFire("!self", "Wake", "", 0, null, entry.entity)
					Log("barikat bitti")
					Barricades.remove(i)
					continue
				}
				local health = entry.door.GetHealth()
				if (health < entry.health)
				{
					health += ((entry.health - health) * entry.keep).tointeger()
					entry.door.SetHealth(health)
				}
				entry.health = health
			}
			if (Barricades.len() > 0 && player != null)
				DoEntFire("!self", "RunScriptCode", "::L4D2VR.Run(::L4D2VR.CheckBarricades)", 0.2, player, player)
		}

		function Drop(slot, x, y, z, vx, vy, vz, pitch, yaw, roll)
		{
			local player = GetListenServerHost()
			if (player == null || player.IsDead() || player.IsIncapacitated())
				return
			local items = Inventory(player)
			local key = "slot" + (slot - 1)
			local weapon = key in items ? items[key] : null
			if (weapon == null)
				return

			local name = weapon.GetClassname()
			player.DropItem(name)
			if (!weapon.IsValid() || NetProps.GetPropEntity(weapon, "m_hOwnerEntity") != null)
				return
			try
			{
				if (Vector(vx, vy, vz).Length() < 70.0 && GiveTo(player, weapon, name, Vector(x, y, z)))
					return
			}
			catch (error) { Fail("elden verme", error) }

			ThrowAngles = QAngle(pitch, yaw, roll)
			Throw(player, weapon, Vector(x, y, z), Vector(vx, vy, vz))
			ThrowAngles = null
		}
	}
}
