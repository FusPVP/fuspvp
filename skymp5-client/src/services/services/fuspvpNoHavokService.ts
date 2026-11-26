import { FormType, MotionType, ObjectReference } from "skyrimPlatform";
import { ClientListener, CombinedController, Sp } from "./clientListener";

// FusPvP: no Havok physics at all. Loose objects (skulls, plates, weapons on
// the ground, moveable statics...) can roll, fly away with a shout or be
// pushed differently on each client, and a skull rolling under Havok was
// followed by a server crash. Every non-actor reference in the loaded cells
// is switched to Keyframed motion: it stays exactly where it is placed.

/** Refs that can be simulated by Havok (actors and statics are left alone). */
const PHYSICS_TYPES = new Set<number>([
  FormType.Misc, FormType.MovableStatic, FormType.Weapon, FormType.Armor,
  FormType.Ammo, FormType.Book, FormType.Ingredient, FormType.Potion,
  FormType.ScrollItem, FormType.SoulGem, FormType.Key, FormType.Light,
  FormType.Flora,
]);

/** The player's cell is swept again this often (dropped items, new 3D). */
const SWEEP_MS = 1500;

export class FuspvpNoHavokService extends ClientListener {
  constructor(private sp: Sp, private controller: CombinedController) {
    super();
    const c = this.controller as any;
    c.on("cellFullyLoaded", (e: any) => this.freezeCell(e.cell));
    c.on("objectLoaded", (e: any) => {
      if (!e.isLoaded) return;
      const ref = this.sp.ObjectReference.from(e.object);
      if (ref) {
        this.frozen.delete(ref.getFormID()); // new 3D = default motion again
        this.freeze(ref);
      }
    });
    this.controller.on("update", () => this.onUpdate());
  }

  private onUpdate(): void {
    const now = Date.now();
    if (now - this.lastSweep < SWEEP_MS) return;
    this.lastSweep = now;
    const player = this.sp.Game.getPlayer();
    const cell = player?.getParentCell();
    if (!cell) return;
    if (cell.getFormID() !== this.lastCell) {
      this.lastCell = cell.getFormID();
      this.frozen.clear();
    }
    this.freezeCell(cell);
  }

  private freezeCell(cell: any): void {
    if (!cell) return;
    const n = cell.getNumRefs(0);
    for (let i = 0; i < n; i++) {
      const ref = cell.getNthRef(i, 0);
      if (ref) this.freeze(ref);
    }
  }

  private freeze(ref: ObjectReference): void {
    try {
      const id = ref.getFormID();
      if (this.frozen.has(id) || !ref.is3DLoaded()) return;
      const base = ref.getBaseObject();
      if (!base || !PHYSICS_TYPES.has(base.getType())) return;
      this.frozen.add(id);
      ref.setMotionType(MotionType.Keyframed, false);
    } catch (e) {
      // ref unloaded meanwhile: it will be handled at its next load
    }
  }

  /** Already keyframed refs; cleared when the player changes cell. */
  private frozen = new Set<number>();
  private lastCell = 0;
  private lastSweep = 0;
}
