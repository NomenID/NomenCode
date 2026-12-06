// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only

let input = "";
process.stdin.setEncoding("utf8");
process.stdin.on("data", (chunk) => { input += chunk; });
process.stdin.on("end", () => {
  let req = {};
  try { req = JSON.parse(input); } catch (e) { req = {}; }
  const text = String(req.text || "");
  const escaped = text.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
  process.stdout.write(JSON.stringify({ html: `<aside class="notice">${escaped}</aside>` }));
});
