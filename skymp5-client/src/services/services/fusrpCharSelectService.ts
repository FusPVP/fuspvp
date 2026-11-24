import { logTrace, logError } from "../../logging";
import { ConnectionMessage } from "../events/connectionMessage";
import { CustomPacketMessage } from "../messages/customPacketMessage";
import { MsgType } from "../../messages";
import { ClientListener, CombinedController, Sp } from "./clientListener";
import { BrowserMessageEvent } from "skyrimPlatform";

// FusRP: character selection in the Skyrim main menu, before spawning.
// The server (spawn.ts, setting "fusrpCharacterSelect") sends a
// "fusrpCharSelect" custom packet when the player already has a character.
// We load the FusRP UI page (served by the game server, data/ui/hud.html),
// show the "Play / Delete character" screen, and send the choice back as a
// "fusrpCharChoice" custom packet.
const FUSRP_UI_HTTP_PORT = 3000;

export class FusrpCharSelectService extends ClientListener {
  constructor(private sp: Sp, private controller: CombinedController) {
    super();
    this.controller.emitter.on("customPacketMessage", (e) => this.onCustomPacketMessage(e));
    this.controller.on("browserMessage", (e) => this.onBrowserMessage(e));
  }

  private onCustomPacketMessage(event: ConnectionMessage<CustomPacketMessage>): void {
    let content: Record<string, unknown>;
    try {
      content = JSON.parse(event.message.contentJsonDump);
    } catch (e) {
      return;
    }
    if (content["customPacketType"] !== "fusrpCharSelect") {
      return;
    }
    this.pendingName = String(content["name"] ?? "");
    logTrace(this, "Character selection requested for", this.pendingName);

    const ip = this.sp.settings["skymp5-client"]["server-ip"] as string;
    this.sp.browser.setVisible(true);
    this.sp.browser.setFocused(true);
    this.sp.browser.loadUrl(`http://${ip}:${FUSRP_UI_HTTP_PORT}/ui/hud.html?v=${Date.now()}`);
    // The page answers "fusrp-ready" once loaded, then we show the screen.
  }

  private onBrowserMessage(e: BrowserMessageEvent): void {
    const args = e.arguments || [];
    if (args[0] === "fusrp-ready" && this.pendingName !== null) {
      this.sp.browser.executeJavaScript(
        `window.fusrpReceive && window.fusrpReceive(${JSON.stringify([{ id: 0, kind: "char-select", name: this.pendingName }])})`,
      );
      return;
    }
    if (args[0] === "fusrp-char" && this.pendingName !== null) {
      const choice = args[1] === "delete" ? "delete" : "play";
      this.pendingName = null;
      this.sp.browser.setFocused(false);
      const message: CustomPacketMessage = {
        t: MsgType.CustomPacket,
        contentJsonDump: JSON.stringify({ customPacketType: "fusrpCharChoice", choice }),
      };
      this.controller.emitter.emit("sendMessage", { message, reliability: "reliable" });
      logTrace(this, "Character choice sent:", choice);
    }
  }

  private pendingName: string | null = null;
}
