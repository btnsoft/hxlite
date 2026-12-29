import haxe.Json;
enum E { A; B(x:Int); }
class C { public var x = 1; var y = "s"; public function new() {} public function f() {} public var p(get, never):Int; function get_p() return 1; }
class Main { static function t(n:String, f:Void->Dynamic) Sys.println(n + ": " + try Std.string(f()) catch (e) "EXC " + e.message);
static function main() {
 for (s in ['', ' ', '{', '[1,', '[1 2]', '{"a"}', '{"a":}', '{a:1}', 'tru', 'nul', 'falsee', '01', '1.', '.5', '-', '1e', '1e5', '1E+2', '-0', '1e999', '99999999999', '2147483648', '-2147483648', '-2147483649', '"a', '"\\q"', '"\\u12"', '"\\u00e9"', '"\\ud83d\\ude00"', '"\\/\\b\\f\\n\\r\\t"', '[1,2,]', '[,1]', '{"a":1,}', '1 1', '[] x', '{"a":1,"a":2}', '"a\nb"', '+1', '--1', '1.5e-3', '1-2', '\t[ ]\r\n', '{}', '{"a":{"b":[null,true,false]}}', "'a'", '[1]]', '"é"','1.2.3','-a','0x10','[1;2]','NaN'])
  t(StringTools.replace(s, "\n", "\\n"), () -> Json.stringify(Json.parse(s)));
 t("null", () -> Json.parse(null));
 t("cls", () -> Json.stringify(new C())); t("enum", () -> Json.stringify([A, B(3)])); t("fn", () -> Json.stringify({f: main, a: 1}));
 t("nan", () -> Json.stringify([Math.NaN, Math.POSITIVE_INFINITY, 1.0, 0.1, 1e21, 1e-7, 123456789012.5]));
 t("map", () -> Json.stringify(["a" => 1, "b" => 2])); t("imap", () -> Json.stringify([1 => "x", 2 => null])); t("list", () -> { var l = new List(); l.add(1); l.add(2); Json.stringify(l); });
 t("date", () -> Json.stringify({d: null, s: "\x01\x7f\"\\/\t\u2028é😀"}));
 t("sp", () -> Json.stringify({a: ([1, {b: []}, []]:Array<Dynamic>), c: {}, d: "x"}, null, "  ")); t("sp2", () -> Json.stringify([[]], null, "\t")); t("spe", () -> Json.stringify({a: [1, 2]}, null, ""));
 t("rep", () -> Json.stringify({a: [1, 2], b: "x"}, (k, v:Dynamic) -> v == 1 ? "one" : k == "b" ? null : v));
 t("repk", () -> { var ks = []; Json.stringify({a: [1, 2], b: {c: 1}}, (k, v) -> { ks.push(k); v; }); ks; });
 t("bytes", () -> Json.stringify(haxe.io.Bytes.ofString("ab"))); t("clsv", () -> Json.stringify(C)); t("str", () -> Json.stringify("a")); t("n", () -> Json.stringify(null));
 t("i64", () -> Json.stringify(haxe.Int64.make(1, 2)));
 t("om", () -> Json.stringify([A => 1])); t("exc", () -> Json.stringify({e: 1.5, b: true}));
}}
