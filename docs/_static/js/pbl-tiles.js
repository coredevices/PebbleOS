// SPDX-FileCopyrightText: 2026 Core Devices LLC
// SPDX-License-Identifier: Apache-2.0

document.addEventListener("DOMContentLoaded", () => {
  const input = document.querySelector(".pbl-tile-filter");
  if (!input) return;
  const tiles = document.querySelectorAll(".pbl-tile");
  input.addEventListener("input", () => {
    const terms = input.value.toLowerCase().split(/\s+/).filter(Boolean);
    tiles.forEach((tile) => {
      const text = tile.textContent.toLowerCase();
      tile.hidden = !terms.every((t) => text.includes(t));
    });
  });
});
