// Hardware-accelerated H.264/AVC decoder bridge for browser .pmf playback via WebCodecs.
// Falls back cleanly to no-op when VideoDecoder is unavailable.
(function () {
  class Hell2kVideoDecoder {
    constructor() {
      this.decoder = null;
      this.canvas = typeof OffscreenCanvas !== "undefined" ? new OffscreenCanvas(480, 272) : null;
      this.ctx = this.canvas ? this.canvas.getContext("2d", { willReadFrequently: true }) : null;
      this.lastRgba = null;
    }

    supported() {
      return typeof VideoDecoder !== "undefined" && !!this.ctx;
    }

    open(width, height) {
      if (!this.supported()) return false;
      this.close();
      this.canvas.width = width || 480;
      this.canvas.height = height || 272;
      this.decoder = new VideoDecoder({
        output: (frame) => {
          try {
            this.ctx.drawImage(frame, 0, 0, this.canvas.width, this.canvas.height);
            this.lastRgba = this.ctx.getImageData(0, 0, this.canvas.width, this.canvas.height).data;
          } finally {
            frame.close();
          }
        },
        error: (err) => console.warn("[webcodecs] H.264 decode error:", err),
      });
      this.decoder.configure({ codec: "avc1.4D401E", optimizeForLatency: true });
      return true;
    }

    feed(nalBytes, timestampUs, isKey) {
      if (!this.decoder || this.decoder.state !== "configured") return;
      this.decoder.decode(
        new EncodedVideoChunk({
          type: isKey ? "key" : "delta",
          timestamp: timestampUs,
          data: nalBytes,
        })
      );
    }

    close() {
      if (this.decoder) {
        try { this.decoder.close(); } catch {}
        this.decoder = null;
      }
      this.lastRgba = null;
    }
  }

  window.hell2kVideo = new Hell2kVideoDecoder();
})();
