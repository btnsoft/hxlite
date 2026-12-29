package haxe.xml;

enum Filter {
	FInt;
	FBool;
	FEnum(values:Array<String>);
	FReg(matcher:EReg);
}

enum Attrib {
	Att(name:String, ?filter:Filter, ?defvalue:String);
}

enum Rule {
	RNode(name:String, ?attribs:Array<Attrib>, ?childs:Rule);
	RData(?filter:Filter);
	RMulti(rule:Rule, ?atLeastOne:Bool);
	RList(rules:Array<Rule>, ?ordered:Bool);
	RChoice(choices:Array<Rule>);
	ROptional(rule:Rule);
}

/* What is wrong, with the elements around it from the outside in. */
private typedef Problem = {where:Array<Xml>, text:String};

/* Compares a document with a grammar and throws the first difference as text. */
class Check {
	static function accepts(f:Null<Filter>, s:String):Bool
		return switch (f) {
			case null: true;
			case FInt: ~/[0-9]+/.match(s);
			case FBool: ["true", "false", "0", "1"].contains(s);
			case FEnum(values): values.contains(s);
			case FReg(r): r.match(s);
		}
	static function ignored(x:Xml) return x.nodeType == Comment || (x.nodeType == PCData && StringTools.trim(x.nodeValue) == "");
	static function mayBeMissing(r:Rule):Bool
		return switch (r) {
			case ROptional(_): true;
			case RMulti(inner, one): one != true || mayBeMissing(inner);
			case RList(rules, _): !Lambda.exists(rules, r -> !mayBeMissing(r));
			case RChoice(rules): Lambda.exists(rules, mayBeMissing);
			case RData(_), RNode(_, _, _): false;
		}

	static function describe(x:Xml):String {
		if (x.nodeType == Element) return "element " + x.nodeName;
		var s = x.nodeValue;
		for (e in [["\r", "\\r"], ["\n", "\\n"], ["\t", "\\t"]]) s = StringTools.replace(s, e[0], e[1]);
		return s.length > 20 ? s.substr(0, 17) + "..." : s;
	}
	static function expected(r:Rule):String
		return switch (r) {
			case RNode(name, _, _): "element " + name;
			case RData(_): "data";
			case RMulti(r, _), ROptional(r): expected(r);
			case RList(rules, _), RChoice(rules): expected(rules[0]);
		}
	static inline function problem(text:String, ?x:Xml):Null<Problem> return {where: x == null ? [] : [x], text: text};

	static function single(x:Xml, r:Rule):Null<Problem> {
		switch (r) {
			case RNode(name, attribs, childs):
				if (x.nodeType != Element || x.nodeName != name) return problem(describe(x) + " while expected element " + name);
				var left = attribs == null ? [] : attribs.copy();
				for (a in x.attributes()) {
					var rule = Lambda.find(left, r -> r.match(Att(_ == a => true, _, _)));
					if (rule == null) return problem("unexpected attribute " + a, x);
					switch (rule) {
						case Att(_, f, _): if (!accepts(f, x.get(a))) return problem("invalid attribute value for " + a, x);
					}
					left.remove(rule);
				}
				for (r in left) switch (r) {
					case Att(a, _, null): return problem("missing required attribute " + a, x);
					case _:
				}
				var p = many(x.iterator(), childs == null ? RList([]) : childs);
				if (p != null) {
					p.where.unshift(x);
					return p;
				}
				for (r in left) switch (r) {
					case Att(a, _, value): x.set(a, value);
				}
				return null;
			case RData(f):
				if (x.nodeType != PCData && x.nodeType != CData) return problem(describe(x) + " while data expected");
				return accepts(f, x.nodeValue) ? null : problem("invalid data format for " + describe(x));
			case RChoice([]): throw "No choice possible";
			case RChoice(rules):
				for (r in rules) if (single(x, r) == null) return null;
				return single(x, rules[0]);
			case ROptional(r): return single(x, r);
			case _: throw "Unexpected " + Std.string(r);
		}
	}
	static function many(all:Iterator<Xml>, r:Rule):Null<Problem> {
		var nodes = [for (x in all) if (!ignored(x)) x];
		switch (r) {
			case RList(rules, ordered):
				var left = rules.copy();
				for (x in nodes) {
					var found = false;
					for (i in 0...left.length) {
						var p = many([x].iterator(), left[i]);
						if (p == null) {
							found = true;
							switch (left[i]) {
								case RMulti(inner, one): if (one) left[i] = RMulti(inner);
								case _: left.splice(i, 1);
							}
							break;
						}
						if (ordered && !mayBeMissing(left[i])) return p;
					}
					if (!found) return problem("Unexpected " + describe(x));
				}
				for (r in left) if (!mayBeMissing(r)) return problem("Missing " + expected(r));
			case RMulti(inner, one):
				for (x in nodes) {
					var p = many([x].iterator(), inner);
					if (p != null) return p;
				}
				if (one && nodes.length == 0) return problem("Missing " + expected(inner));
			case _:
				if (nodes.length == 0) return r.match(ROptional(_)) ? null : problem("Missing " + expected(r));
				var p = single(nodes[0], r);
				if (p != null) return p;
				if (nodes.length > 1) return problem("Unexpected " + describe(nodes[1]));
		}
		return null;
	}
	static function report(p:Null<Problem>)
		if (p != null) throw (p.where.length == 0 ? "" : "In " + [for (x in p.where) x.nodeName].join(".") + ": ") + p.text;

	public static function checkNode(x:Xml, r:Rule) report(many([x].iterator(), r));
	public static function checkDocument(x:Xml, r:Rule) {
		if (x.nodeType != Document) throw "Document expected";
		report(many(x.iterator(), r));
	}
}
