/* Pure window geometry: the pointer position and the window rectangle are
 * separate coordinate spaces. Reusable by the browser demo and Node tests. */
(function (root, create) {
  const api = create();
  if (typeof module === 'object' && module.exports) module.exports = api;
  root.LumiraGeometry = api;
})(typeof globalThis === 'object' ? globalThis : this, function () {
  'use strict';
  function clamp(value, min, max) { return Math.max(min, Math.min(max, value)); }
  function move(start, pointerStart, pointerNow, viewport) {
    const dx = pointerNow.x - pointerStart.x;
    const dy = pointerNow.y - pointerStart.y;
    return {
      x: clamp(start.x + dx, -start.w + 96, viewport.w - 96),
      y: clamp(start.y + dy, 0, viewport.h - 42),
      w: start.w,
      h: start.h
    };
  }
  function resize(start, pointerStart, pointerNow, viewport) {
    return {
      x: start.x,
      y: start.y,
      w: clamp(start.w + pointerNow.x - pointerStart.x, 330, Math.max(330, viewport.w - start.x - 4)),
      h: clamp(start.h + pointerNow.y - pointerStart.y, 250, Math.max(250, viewport.h - start.y - 4))
    };
  }
  return Object.freeze({ move, resize });
});
