class Main { static function main() {
  var s = ""; var parts = ["a", "é", "日", "😀", "z", "ß"]; var seed = 7;
  function r(n:Int) { seed = (seed * 1103 + 12345) % 1000003; return seed % n; }
  for (i in 0...400) s += parts[r(6)];
  var t = s + "q", h = 0;
  for (i in 0...6000) {
    var u = r(3) == 0 ? t : s, k = r(u.length + 3) - 1;
    var c = u.charCodeAt(k); h = (h * 31 + (c == null ? -1 : c)) % 1000003;
    h = (h * 31 + u.charAt(k).length + u.indexOf("日", k) + u.lastIndexOf("ß", k)) % 1000003;
    var q = u.substr(k, r(9)) + u.substring(k, r(400)); h = (h * 31 + q.length) % 1000003;
    if (q.length > 0) h = (h * 31 + q.charCodeAt(q.length - 1) + q.charCodeAt(0)) % 1000003;
    if (i % 1000 == 0) trace(i, h, q.substr(0, 12));
  }
  trace(h); trace(s.substr(0, 40));
} }
