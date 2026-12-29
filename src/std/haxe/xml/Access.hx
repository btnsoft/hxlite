package haxe.xml;

private abstract NodeAccess(Xml) from Xml {
	@:op(a.b) public function resolve(name:String):Access {
		var x = this.elementsNamed(name).next();
		if (x == null) throw (this.nodeType == Xml.Document ? "Document" : this.nodeName) + " is missing element " + name;
		return new Access(x);
	}
}

private abstract AttribAccess(Xml) from Xml {
	@:op(a.b) public function resolve(name:String):String {
		notDocument(this, name);
		var v = this.get(name);
		if (v == null) throw this.nodeName + " is missing attribute " + name;
		return v;
	}
	@:op(a.b) function _hx_set(name:String, value:String):String {
		notDocument(this, name);
		this.set(name, value);
		return value;
	}
	public static function notDocument(x:Xml, name:String) if (x.nodeType == Xml.Document) throw "Cannot access document attribute " + name;
}

private abstract HasAttribAccess(Xml) from Xml {
	@:op(a.b) public function resolve(name:String):Bool {
		AttribAccess.notDocument(this, name);
		return this.exists(name);
	}
}

private abstract HasNodeAccess(Xml) from Xml {
	@:op(a.b) public function resolve(name:String):Bool return this.elementsNamed(name).hasNext();
}

private abstract NodeListAccess(Xml) from Xml {
	@:op(a.b) public function resolve(name:String):Array<Access> return [for (x in this.elementsNamed(name)) new Access(x)];
}

abstract Access(Xml) {
	public var x(get, never):Xml;
	public var name(get, never):String;
	public var innerData(get, never):String;
	public var innerHTML(get, never):String;
	public var node(get, never):NodeAccess;
	public var nodes(get, never):NodeListAccess;
	public var att(get, never):AttribAccess;
	public var has(get, never):HasAttribAccess;
	public var hasNode(get, never):HasNodeAccess;
	public var elements(get, never):Iterator<Access>;

	public inline function new(x:Xml) {
		if (x.nodeType != Xml.Document && x.nodeType != Xml.Element) throw "Invalid nodeType " + x.nodeType;
		this = x;
	}

	public inline function get_x() return this;
	inline function get_name() return this.nodeType == Xml.Document ? "Document" : this.nodeName;
	inline function get_node():NodeAccess return x;
	inline function get_nodes():NodeListAccess return x;
	inline function get_att():AttribAccess return x;
	inline function get_has():HasAttribAccess return x;
	inline function get_hasNode():HasNodeAccess return x;
	function get_elements():Iterator<Access> return [for (e in this.elements()) new Access(e)].iterator();

	function get_innerData() {
		var kids = [for (c in this) c];
		if (kids.length == 0) throw name + " does not have data";
		inline function blank(x:Xml) return x.nodeType == Xml.PCData && StringTools.trim(x.nodeValue) == "";
		if (kids.length > 1) {
			/* a CDATA section may be wrapped in white space */
			if (kids[1].nodeType == Xml.CData && blank(kids[0]) && (kids.length == 2 || (kids.length == 3 && blank(kids[2])))) return kids[1].nodeValue;
			throw name + " does not only have data";
		}
		if (kids[0].nodeType != Xml.PCData && kids[0].nodeType != Xml.CData) throw name + " does not have data";
		return kids[0].nodeValue;
	}
	function get_innerHTML() return [for (c in this) Printer.print(c)].join("");
}
