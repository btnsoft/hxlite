package haxe.rtti;

import haxe.rtti.CType;
import haxe.xml.Access;

/* Turns XML type descriptions into values and merges those of several platforms. */
class XmlParser {
	public var root:TypeRoot;

	var curplatform:String;

	public function new() root = [];

	/* ---- order ---- */

	public function sort(?l:TypeRoot) {
		if (l == null) l = root;
		inline function key(t:TypeTree) return switch t {
			case TPackage(name, _, _): " " + name;
			case _: TypeApi.typeInfos(t).path;
		}
		l.sort((a, b) -> key(a) > key(b) ? 1 : -1);
		for (t in l) switch t {
			case TPackage(_, _, subs): sort(subs);
			case TClassdecl(c):
				sortFields(c.fields);
				sortFields(c.statics);
			case _:
		}
	}

	/* Variables, then the constructor, then methods by name. */
	function sortFields(a:Array<ClassField>) {
		function rank(f:ClassField) return TypeApi.isVar(f.type) ? 0 : 1;
		a.sort((x, y) -> {
			var d = rank(x) - rank(y);
			if (d != 0) d
			else if (x.name == "new") -1
			else if (y.name == "new") 1
			else x.name > y.name ? 1 : -1;
		});
	}

	/* ---- merging ---- */

	public function process(x:Xml, platform:String) {
		curplatform = platform;
		for (e in x.elements()) merge(processElement(e));
	}

	public dynamic function newField(c:Classdef, f:ClassField) {}

	function here(p:Platforms) if (curplatform != null) p.push(curplatform);

	function mergeRights(a:ClassField, b:ClassField) {
		if (a.get == RInline && a.set == RNo && b.get == RNormal && b.set == RMethod) {
			a.get = RNormal;
			a.set = RMethod;
			return true;
		}
		return Type.enumEq(a.get, b.get) && Type.enumEq(a.set, b.set);
	}

	function mergeDoc(a:ClassField, b:ClassField) {
		if (a.doc == null) a.doc = b.doc else if (b.doc == null) b.doc = a.doc;
		return true;
	}

	function mergeFields(a:ClassField, b:ClassField) {
		if (TypeApi.fieldEq(a, b)) return true;
		if (a.name != b.name) return false;
		return (mergeRights(a, b) || mergeRights(b, a)) && mergeDoc(a, b) && TypeApi.fieldEq(a, b);
	}

	function mergeList(c:Classdef, into:Array<ClassField>, from:Array<ClassField>)
		for (f in from) {
			var same = Lambda.find(into, g -> mergeFields(g, f));
			if (same != null) here(same.platforms);
			else {
				newField(c, f);
				into.push(f);
			}
		}

	function mergeClasses(c:Classdef, d:Classdef) {
		if (c.isInterface != d.isInterface) return false;
		here(c.platforms);
		if (c.isExtern != d.isExtern) c.isExtern = false;
		mergeList(c, c.fields, d.fields);
		mergeList(c, c.statics, d.statics);
		return true;
	}

	function mergeEnums(e:Enumdef, d:Enumdef) {
		if (e.isExtern != d.isExtern) return false;
		here(e.platforms);
		for (k in d.constructors) {
			var same = Lambda.find(e.constructors, q -> TypeApi.constructorEq(q, k));
			if (same == null) e.constructors.push(k) else here(same.platforms);
		}
		return true;
	}

	function mergeTypedefs(t:Typedef, d:Typedef) {
		if (curplatform == null) return false;
		here(t.platforms);
		t.types.set(curplatform, d.type);
		return true;
	}

	function mergeAbstracts(a:Abstractdef, d:Abstractdef) {
		if (curplatform == null || a.to.length != d.to.length || a.from.length != d.from.length) return false;
		for (i => x in a.to) if (!TypeApi.typeEq(x.t, d.to[i].t)) return false;
		for (i => x in a.from) if (!TypeApi.typeEq(x.t, d.from[i].t)) return false;
		if (d.impl != null) mergeClasses(a.impl, d.impl);
		here(a.platforms);
		return true;
	}

	/* The list of a package, created on the way. */
	function packageList(path:Array<String>):TypeRoot {
		var cur = root, full = "";
		for (p in path) {
			full = full == "" ? p : full + "." + p;
			var next = null;
			for (t in cur) switch t {
				case TPackage(name, _, subs) if (name == p && next == null): next = subs;
				case _:
			}
			if (next == null) cur.push(TPackage(p, full, next = []));
			cur = next;
		}
		return cur;
	}

	function merge(t:TypeTree) {
		var inf = TypeApi.typeInfos(t);
		var pack = inf.path.split(".");
		pack.pop();
		var list = packageList(pack);
		for (old in list) {
			if (old.match(TPackage(_))) continue;
			var was = TypeApi.typeInfos(old);
			if (was.path != inf.path) continue;
			if (inf.doc == null) inf.doc = was.doc else if (was.doc == null) was.doc = inf.doc;
			if (was.path == "haxe._Int64.NativeInt64") continue;
			var sameKind = true;
			if (was.module == inf.module && was.doc == inf.doc && was.isPrivate == inf.isPrivate) {
				var done = switch [old, t] {
					case [TClassdecl(a), TClassdecl(b)]: mergeClasses(a, b);
					case [TEnumdecl(a), TEnumdecl(b)]: mergeEnums(a, b);
					case [TTypedecl(a), TTypedecl(b)]: mergeTypedefs(a, b);
					case [TAbstractdecl(a), TAbstractdecl(b)]: mergeAbstracts(a, b);
					case [TTypedecl(_), _]: false;
					case _: sameKind = false;
				}
				if (done) return;
			}
			var why = if (was.module != inf.module) 'module ${inf.module} should be ${was.module}';
				else if (was.doc != inf.doc) "documentation is different";
				else if (was.isPrivate != inf.isPrivate) "private flag is different";
				else if (!sameKind) "type kind is different";
				else "could not merge definition";
			throw 'Incompatibilities between ${was.path} in ${was.platforms.join(",")} and $curplatform ($why)';
		}
		list.push(t);
	}

	/* ---- reading ---- */

	public function processElement(x:Xml):TypeTree {
		var e = new Access(x);
		return switch e.name {
			case "class": TClassdecl(xclass(e));
			case "enum": TEnumdecl(xenum(e));
			case "typedef": TTypedecl(xtypedef(e));
			case "abstract": TAbstractdecl(xabstract(e));
			case _: xerror(e);
		}
	}

	function xerror(e:Access):Dynamic throw "Invalid " + e.name;

	function attribute(e:Access, name:String):Null<String> return e.x.get(name);

	function names(s:String):Array<String> {
		var l = s.split(":");
		return l[0] == "" ? [] : l;
	}

	function platformList():Platforms return curplatform == null ? [] : [curplatform];

	function rights(s:Null<String>):Rights
		return switch s {
			case null: RNormal;
			case "null": RNo;
			case "method": RMethod;
			case "dynamic": RDynamic;
			case "inline": RInline;
			case _: RCall(s);
		}

	function first(e:Access):CType return xtype(new Access(e.x.firstElement()));

	function xmeta(e:Access):MetaData
		return [for (m in e.nodes.m) {name: m.att.n, params: [for (p in m.nodes.e) p.innerHTML]}];

	function xtypeparams(e:Access):Array<CType> return [for (t in e.elements) xtype(t)];

	function xpath(e:Access):PathParams return {path: e.att.path, params: xtypeparams(e)};

	function xclass(e:Access):Classdef {
		var d:Classdef = {
			path: e.att.path,
			module: attribute(e, "module"),
			file: attribute(e, "file"),
			params: names(e.att.params),
			doc: null,
			isPrivate: e.x.exists("private"),
			isExtern: e.x.exists("extern"),
			isFinal: e.x.exists("final"),
			isInterface: e.x.exists("interface"),
			superClass: null,
			interfaces: [],
			fields: [],
			statics: [],
			tdynamic: null,
			platforms: platformList(),
			meta: []
		};
		for (k in e.elements) switch k.name {
			case "haxe_doc": d.doc = k.innerData;
			case "meta": d.meta = xmeta(k);
			case "extends" if (!d.isInterface): d.superClass = xpath(k);
			case "extends" | "implements": d.interfaces.push(xpath(k));
			case "haxe_dynamic": d.tdynamic = first(k);
			case _: (k.x.exists("static") ? d.statics : d.fields).push(xclassfield(k));
		}
		return d;
	}

	function xclassfield(e:Access, defPublic = false):ClassField {
		var parts = e.elements;
		var type = xtype(parts.next());
		var line = attribute(e, "line"), params = attribute(e, "params");
		var f:ClassField = {
			name: e.name,
			type: type,
			isPublic: defPublic || e.x.exists("public"),
			isFinal: e.x.exists("final"),
			isOverride: e.x.exists("override"),
			line: line == null ? null : Std.parseInt(line),
			doc: null,
			get: rights(attribute(e, "get")),
			set: rights(attribute(e, "set")),
			params: params == null ? [] : names(params),
			platforms: platformList(),
			meta: [],
			overloads: null,
			expr: attribute(e, "expr")
		};
		for (k in parts) switch k.name {
			case "haxe_doc": f.doc = k.innerData;
			case "meta": f.meta = xmeta(k);
			case "overloads": f.overloads = [for (o in k.elements) xclassfield(o)];
			case _: xerror(k);
		}
		return f;
	}

	function xenum(e:Access):Enumdef {
		var d:Enumdef = {
			path: e.att.path,
			module: attribute(e, "module"),
			file: attribute(e, "file"),
			params: names(e.att.params),
			doc: null,
			isPrivate: e.x.exists("private"),
			isExtern: e.x.exists("extern"),
			constructors: [],
			platforms: platformList(),
			meta: []
		};
		for (k in e.elements) switch k.name {
			case "haxe_doc": d.doc = k.innerData;
			case "meta": d.meta = xmeta(k);
			case _: d.constructors.push(xenumfield(k));
		}
		return d;
	}

	function xenumfield(e:Access):EnumField {
		var args = null;
		if (e.has.a) {
			var types = e.elements;
			args = [for (n in e.att.a.split(":")) {
				var opt = StringTools.startsWith(n, "?");
				{name: opt ? n.substr(1) : n, opt: opt, t: xtype(types.next())};
			}];
		}
		return {
			name: e.name,
			args: args,
			doc: e.hasNode.haxe_doc ? e.node.haxe_doc.innerData : null,
			meta: e.hasNode.meta ? xmeta(e.node.meta) : [],
			platforms: platformList()
		};
	}

	function xcasts(e:Access):Array<{t:CType, field:Null<String>}>
		return [for (k in e.elements) {t: first(k), field: attribute(k, "field")}];

	function xabstract(e:Access):Abstractdef {
		var d:Abstractdef = {
			path: e.att.path,
			module: attribute(e, "module"),
			file: attribute(e, "file"),
			params: names(e.att.params),
			doc: null,
			isPrivate: e.x.exists("private"),
			platforms: platformList(),
			meta: [],
			athis: null,
			to: [],
			from: [],
			impl: null
		};
		for (k in e.elements) switch k.name {
			case "haxe_doc": d.doc = k.innerData;
			case "meta": d.meta = xmeta(k);
			case "to": d.to = xcasts(k);
			case "from": d.from = xcasts(k);
			case "impl": d.impl = xclass(k.node.resolve("class"));
			case "this": d.athis = first(k);
			case _: xerror(k);
		}
		return d;
	}

	function xtypedef(e:Access):Typedef {
		var d:Typedef = {
			path: e.att.path,
			module: attribute(e, "module"),
			file: attribute(e, "file"),
			params: names(e.att.params),
			doc: null,
			isPrivate: e.x.exists("private"),
			type: null,
			types: new Map(),
			platforms: platformList(),
			meta: []
		};
		for (k in e.elements) switch k.name {
			case "haxe_doc": d.doc = k.innerData;
			case "meta": d.meta = xmeta(k);
			case _: d.type = xtype(k);
		}
		if (curplatform != null) d.types.set(curplatform, d.type);
		return d;
	}

	function xtype(e:Access):CType
		return switch e.name {
			case "unknown": CUnknown;
			case "e": CEnum(e.att.path, xtypeparams(e));
			case "c": CClass(e.att.path, xtypeparams(e));
			case "t": CTypedef(e.att.path, xtypeparams(e));
			case "x": CAbstract(e.att.path, xtypeparams(e));
			case "d": CDynamic(e.x.firstElement() == null ? null : first(e));
			case "f": xfunction(e);
			case "a":
				CAnonymous([for (k in e.elements) {
					var f = xclassfield(k, true);
					f.platforms = [];
					f;
				}]);
			case _: xerror(e);
		}

	function xfunction(e:Access):CType {
		var types = xtypeparams(e), ret = types.pop();
		var labels = e.att.a.split(":"), values = e.has.v ? e.att.v.split(":") : [];
		var args:Array<FunctionArgument> = [for (i => t in types) {
			var n = i < labels.length ? labels[i] : "", v = values[i];
			var opt = StringTools.startsWith(n, "?");
			{name: opt ? n.substr(1) : n, opt: opt, t: t, value: v == "" ? null : v};
		}];
		return CFunction(args, ret);
	}
}
