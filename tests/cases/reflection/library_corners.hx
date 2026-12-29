import haxe.xml.Check;
typedef N = {v:Int, k:Int, ?next:N, ?prev:N};
class Node { public var v:Int; public var k:Int; public var next:Node; public var prev:Node; public function new(v, k) { this.v = v; this.k = k; } }
class Main { static function main() {
	var r = RNode("a", [Att("id", FInt), Att("x", FBool, "true"), Att("e", FEnum(["p", "q"]), "p")], RList([RMulti(RNode("b"), true), ROptional(RNode("c", RData(FReg(~/^z/))))], true));
	for (s in ['<a id="1"><b/><b/></a>', '<a id="1"><b/><c>zz</c></a>', '<a id="1"><b/><c>y y y y y y y y y y y y y y</c></a>', '<a id="1"/>', '<a><b/></a>', '<a id="q"><b/></a>', '<a id="1" w=""><b/></a>', '<a id="1" e="z"><b/></a>', '<b/>', '<a id="2"><c>z</c></a>', '<a id="1"><b/><d/></a>', '<a id="1"> <b>\n</b><!-- x --> </a>', '<a id="1"><b>t</b></a>', '<a id="1"><b/><c>z</c><c>z</c></a>', '<a id="3"><b/></a><a/>', ''])
		{ var x = Xml.parse(s); try { Check.checkDocument(x, r); Sys.println("ok " + x); } catch (e:String) Sys.println(e); }
	for (q in [RChoice([RNode("p"), RNode("q")]), RMulti(RNode("q")), RList([RNode("q"), RNode("p")]), RData(), ROptional(RNode("p"))]) for (s in ["<p/>", "<q/>", "t"]) try { Check.checkNode(Xml.parse(s).firstChild(), q); Sys.println("ok"); } catch (e:String) Sys.println(e);
	try Check.checkNode(Xml.parse("<p/>").firstChild(), RChoice([])) catch (e:String) Sys.println(e);
	var l:Node = null; for (i in 0...20) { var n = new Node(i * 7 % 5, i); n.next = l; l = n; }
	l = haxe.ds.ListSort.sort(l, (a, b) -> a.v - b.v); var s = "", last = null; var p = l; while (p != null) { s += p.v + "/" + p.k + " "; last = p; p = p.next; } Sys.println(s); Sys.println(l.prev == null); Sys.println(l.prev == last); s = ""; for (i in 0...19) { s += last.k + " "; last = last.prev; } Sys.println(s);
	var h = new haxe.http.HttpBase("u"); h.setHeader("a", "b"); h.setParameter("a", "b"); @:privateAccess { h.onData = d -> Sys.println(d); h.success(haxe.io.Bytes.ofString("hey")); Sys.println(h.hasOnData()); } Sys.println(h.responseData); try h.request() catch (e) Sys.println(e.message);
	Sys.println((haxe.http.HttpStatus.NotFound:Int) + (haxe.http.HttpMethod.Post:String) + (haxe.io.Mime.TextHtml:String) + (haxe.io.Scheme.File:String));
	try sys.db.Sqlite.open("x") catch (e) Sys.println(e.message);
	try new haxe.ds.WeakMap<{}, Int>() catch (e) Sys.println(e.message);
	var da:haxe.DynamicAccess<Int> = {a: 1, b: 2}; for (v in new haxe.iterators.DynamicAccessIterator(da)) Sys.println(v); for (k => v in new haxe.iterators.DynamicAccessKeyValueIterator(da)) Sys.println(k + v);
	Sys.println(Type.typeof(new sys.net.Address())); Sys.println(new sys.net.Host("10.0.0.1").ip + " " + new sys.net.Host("127.0.0.1")); var a = new sys.net.Address(); a.port = 3; Sys.println(a.compare(new sys.net.Address()) + " " + a.clone().port);
} }
