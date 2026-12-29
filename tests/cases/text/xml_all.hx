import haxe.xml.*; import haxe.xml.Check;
@:meta1(1, "a") @flag class M { @a public var x:Int; @b(2) public static function s() {} @c function f() {} @d public function new() {} }
@e enum Em { @f A; B(x:Int); }
@j interface Ij { @k function z():Void; }
class Main { static function t(n:String, f:Void->Dynamic) Sys.println(n + ": " + try Std.string(f()) catch (e) "EXC " + Std.string(e));
static function l(...r:Dynamic):Array<Dynamic> return r.toArray();
static var src = '<?xml version="1.0"?><!DOCTYPE a><a b="1" c="x&amp;y&quot;"><!-- c --><d/>t &lt; <![CDATA[<raw>]]><e><f>1</f><f>2</f></e></a>';
static function main() {
 t("meta", () -> l(haxe.rtti.Meta.getType(M), haxe.rtti.Meta.getFields(M), haxe.rtti.Meta.getStatics(M), haxe.rtti.Meta.getType(Em), haxe.rtti.Meta.getFields(Em), haxe.rtti.Meta.getType(Ij), haxe.rtti.Meta.getType(Main)));
 var x = Xml.parse(src);
 t("ts", () -> x.toString()); t("pp", () -> Printer.print(x, true)); t("pf", () -> Printer.print(x));
 var a = x.firstElement();
 t("at", () -> l(a.nodeName, a.get("b"), a.get("c"), a.get("z"), a.exists("b"), [for (k in a.attributes()) k], { a.set("n", "<\"'>&"); a.remove("b"); a.toString().substr(0, 40); }));
 t("ch", () -> [for (c in a) c.nodeType + ":" + (c.nodeType == Element ? c.nodeName : c.nodeValue)]);
 t("el", () -> l([for (e in a.elements()) e.nodeName], [for (e in a.elementsNamed("d")) e.nodeName], a.firstChild().nodeType, a.firstElement().nodeName, a.parent == x, x.parent));
 t("mod", () -> { var d = Xml.createDocument(), r = Xml.createElement("r"), q = Xml.createElement("q"); d.addChild(r); r.addChild(Xml.createPCData("a<b&")); r.insertChild(q, 0); r.addChild(Xml.createCData("x")); r.addChild(Xml.createComment("c")); r.addChild(Xml.createProcessingInstruction("pi x")); d.insertChild(Xml.createDocType("dt"), 0); q.set("k", "v"); var s = d.toString(); l(s, r.removeChild(q), r.removeChild(q), q.parent, d); });
 t("mv", () -> { var p = Xml.createElement("p"), q = Xml.createElement("q"), c = Xml.createElement("c"); p.addChild(c); q.addChild(c); l(p, q); });
 t("e1", () -> Xml.createPCData("x").nodeName); t("e2", () -> Xml.createElement("x").nodeValue); t("e3", () -> Xml.createPCData("x").get("a")); t("e4", () -> { Xml.createPCData("x").addChild(Xml.createElement("x")); 0; }); t("e5", () -> { Xml.createDocument().set("a", "b"); 0; }); t("e6", () -> Xml.createElement("x").firstElement()); t("e7", () -> { var e = Xml.createElement("x"); e.nodeName = "y"; e; }); t("e8", () -> Xml.createElement("x").firstChild());
 for (s in ["<a>", "<a></b>", "</a>", "<a b></a>", "<a b=1/>", "<a b='1' b='2'/>", "text", "", "<a>&foo;&#65;&#x42;</a>", "<a", "<a/><b/>", "<!-- x", "<a b='<'/>", "<?x", "<![CDATA[", "<a:b c:d='1'/>", "<a>\n <b/>\n</a>"]) { t("p " + s, () -> Xml.parse(s).toString()); t("s " + s, () -> haxe.xml.Parser.parse(s, true).toString()); }
 t("acc", () -> { var c = new Access(Xml.parse(src).firstElement()); l(c.name, c.att.b, c.has.z, c.hasNode.d, c.node.e.nodes.f.map(n -> n.innerData), c.node.e.innerHTML, [for (e in c.elements) e.name]); });
 t("ace", () -> new Access(Xml.parse(src).firstElement()).att.zz); t("acn", () -> new Access(Xml.parse(src).firstElement()).node.zz); t("aci", () -> new Access(Xml.parse(src).firstElement()).innerData); t("acd", () -> new Access(Xml.parse(src)).name); t("ach", () -> new Access(Xml.parse("<a><![CDATA[q]]></a>").firstElement()).innerData);
 var rule = RNode("a", [Att("b", FInt), Att("o", FBool, "true")], RList([RMulti(RNode("i", [], RData(FReg(~/^[a-z]+$/)))), ROptional(RNode("j")), RChoice([RNode("k"), RNode("m")])], true));
 for (s in ["<a b='1'><i>x</i><i>y</i><k/></a>", "<a b='x'><k/></a>", "<a><k/></a>", "<a b='1' z='1'><k/></a>", "<a b='1'><i>9</i><k/></a>", "<a b='1'></a>", "<a b='1'><j/><m/><q/></a>", "<b/>", "<a b='1'><m/><j/></a>"]) t("ck " + s, () -> { var d = Xml.parse(s); Check.checkDocument(d, rule); d; });
}}
