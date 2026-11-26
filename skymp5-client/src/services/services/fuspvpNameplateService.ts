import { FormView } from "../../view/formView";
import { ClientListener, CombinedController, Sp } from "./clientListener";

// FusPvP: nicknames above players are drawn by the FusPvP HUD page
// (data/ui/hud.html, Montserrat like the rest of the UI) instead of
// SkyrimPlatform texts, with a coloured dot while the player talks (voice
// chat). FormView decides which nicknames are visible and where; this
// service sends the list to the page when it changes.

/** An entry not refreshed by FormView for this long is gone (actor despawned). */
const STALE_MS = 500;

export class FuspvpNameplateService extends ClientListener {
  constructor(private sp: Sp, private controller: CombinedController) {
    super();
    this.controller.on("update", () => this.onUpdate());
  }

  private onUpdate(): void {
    // The page announces itself with "fuspvp-ready" (see the gamemode UI bridge).
    if (!(globalThis as any).fuspvpPageReady) {
      this.lastSent = "";
      return;
    }
    const now = Date.now();
    const list: unknown[] = [];
    FormView.nameplates.forEach((n, id) => {
      if (now - n.at > STALE_MS) {
        FormView.nameplates.delete(id);
        return;
      }
      list.push([id, Math.round(n.x * 2000) / 2000, Math.round(n.y * 2000) / 2000, n.name, n.talking]);
    });
    const json = JSON.stringify(list);
    if (json === this.lastSent) return;
    this.lastSent = json;
    this.sp.browser.executeJavaScript(`window.fuspvpNameplates && window.fuspvpNameplates(${json})`);
  }

  private lastSent = "";
}
