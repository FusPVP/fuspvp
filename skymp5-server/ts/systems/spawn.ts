import { Settings } from "../settings";
import { System, Log, SystemContext } from "./system";

type Mp = any; // TODO

function randomInteger(min: number, max: number) {
  const rand = min + Math.random() * (max + 1 - min);
  return Math.floor(rand);
}

// FusPvP: optional character selection before spawning (server setting
// "fuspvpCharacterSelect": true). When the player already has a character,
// spawning is put on hold and the client (still in the Skyrim main menu)
// receives a "fuspvpCharSelect" custom packet. It answers with a
// "fuspvpCharChoice" custom packet: "play" spawns the existing character,
// "delete" destroys it and creates a new one (race menu).
interface PendingSpawn {
  userProfileId: number;
  discordRoleIds: string[];
  discordId?: string;
}

export class Spawn implements System {
  systemName = "Spawn";
  constructor(private log: Log) { }

  private pending = new Map<number, PendingSpawn>();
  private spawnFn: ((userId: number, p: PendingSpawn, forceNew: boolean) => void) | null = null;

  async initAsync(ctx: SystemContext): Promise<void> {
    const settingsObject = await Settings.get();
    const characterSelect = !!(settingsObject as any).allSettings?.fuspvpCharacterSelect;

    const spawn = (userId: number, p: PendingSpawn, forceNew: boolean) => {
      const { userProfileId, discordRoleIds, discordId } = p;
      const { startPoints } = settingsObject;
      const mp = ctx.svr as unknown as Mp;
      let actorId = ctx.svr.getActorsByProfileId(userProfileId)[0];
      if (actorId && forceNew) {
        // Reset instead of destroyActor: destroying leaves the destroyed actor
        // in the profile index (getActorsByProfileId), which then breaks every
        // following login ("Form with id ... doesn't exist"). Without an
        // appearance the gamemode treats it as a character to create again
        // (back to spawn + race menu).
        this.log("Resetting character", actorId.toString(16));
        mp.set(actorId, "appearance", null);
      }
      if (actorId) {
        // Let the gamemode adjust the character (position, inventory...) BEFORE
        // the client loads it: once the client is in the race menu it no
        // longer applies inventory updates.
        const beforeLoad = (ctx.svr as any).onFuspvpBeforeLoad;
        if (typeof beforeLoad === "function") {
          try {
            beforeLoad(actorId);
          } catch (e) {
            console.error("onFuspvpBeforeLoad failed", e);
          }
        }
        this.log("Loading character", actorId.toString(16));
        ctx.svr.setEnabled(actorId, true);
        ctx.svr.setUserActor(userId, actorId);
      } else {
        const idx = randomInteger(0, startPoints.length - 1);
        actorId = ctx.svr.createActor(
          0,
          startPoints[idx].pos,
          startPoints[idx].angleZ,
          +startPoints[idx].worldOrCell,
          userProfileId
        );
        this.log("Creating character", actorId.toString(16));
        ctx.svr.setUserActor(userId, actorId);
        ctx.svr.setRaceMenuOpen(actorId, true);
      }

      mp.set(actorId, "private.discordRoles", discordRoleIds);

      if (discordId !== undefined) {
        // This helps us to test if indexes registration works in LoadForm or not
        if (mp.get(actorId, "private.indexed.discordId") !== discordId) {
          mp.set(actorId, "private.indexed.discordId", discordId);
        }

        const forms = mp.findFormsByPropertyValue("private.indexed.discordId", discordId) as number[];
        console.log(`Found forms ${forms}`);
      }
    };
    this.spawnFn = spawn;

    const listenerFn = (userId: number, userProfileId: number, discordRoleIds: string[], discordId?: string) => {
      const p: PendingSpawn = { userProfileId, discordRoleIds, discordId };
      const existing = ctx.svr.getActorsByProfileId(userProfileId)[0];
      const mp = ctx.svr as unknown as Mp;
      const appearance = existing ? mp.get(existing, "appearance") : undefined;
      if (characterSelect && existing && appearance) {
        // FusPvP: ask the player first (Skyrim main menu)
        this.pending.set(userId, p);
        this.log("Character selection for user", userId, "actor", existing.toString(16));
        ctx.svr.sendCustomPacket(userId, JSON.stringify({
          customPacketType: "fuspvpCharSelect",
          name: appearance.name || ctx.svr.getActorName(existing),
        }));
        return;
      }
      spawn(userId, p, false);
    };
    ctx.gm.on("spawnAllowed", listenerFn);
    (ctx.svr as any)._onSpawnAllowed = listenerFn;
  }

  customPacket(userId: number, type: string, content: Record<string, unknown>, ctx: SystemContext): void {
    if (type !== "fuspvpCharChoice") {
      return;
    }
    const p = this.pending.get(userId);
    if (!p || !this.spawnFn) {
      return;
    }
    this.pending.delete(userId);
    const forceNew = content["choice"] === "delete";
    this.log("Character choice for user", userId, forceNew ? "delete" : "play");
    this.spawnFn(userId, p, forceNew);
  }

  disconnect(userId: number, ctx: SystemContext): void {
    this.pending.delete(userId);
    const actorId = ctx.svr.getUserActor(userId);
    if (actorId !== 0) {
      ctx.svr.setEnabled(actorId, false);
    }
  }
}
