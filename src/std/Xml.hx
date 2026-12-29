enum abstract XmlType(Int) {
	var Element = 0;
	var PCData = 1;
	var CData = 2;
	var Comment = 3;
	var DocType = 4;
	var ProcessingInstruction = 5;
	var Document = 6;

	public function toString():String
		return switch (cast this : XmlType) {
			case Element: "Element";
			case PCData: "PCData";
			case CData: "CData";
			case Comment: "Comment";
			case DocType: "DocType";
			case ProcessingInstruction: "ProcessingInstruction";
			case Document: "Document";
		}
}

class Xml {
	static public var Element(default, never) = XmlType.Element;
	static public var PCData(default, never) = XmlType.PCData;
	static public var CData(default, never) = XmlType.CData;
	static public var Comment(default, never) = XmlType.Comment;
	static public var DocType(default, never) = XmlType.DocType;
	static public var ProcessingInstruction(default, never) = XmlType.ProcessingInstruction;
	static public var Document(default, never) = XmlType.Document;

	public var nodeType(default, null):XmlType;
	@:isVar public var nodeName(get, set):String;
	@:isVar public var nodeValue(get, set):String;
	public var parent(default, null):Xml;

	var children:Array<Xml>;
	var attributeMap:Map<String, String>;

	function new(type:XmlType) {
		nodeType = type;
		children = [];
		attributeMap = new Map();
	}

	static function leaf(type:XmlType, data:String):Xml {
		var x = new Xml(type);
		x.nodeValue = data;
		return x;
	}

	static public function parse(str:String):Xml return haxe.xml.Parser.parse(str);
	static public function createElement(name:String):Xml {
		var x = new Xml(Element);
		x.nodeName = name;
		return x;
	}
	static public function createPCData(data:String):Xml return leaf(PCData, data);
	static public function createCData(data:String):Xml return leaf(CData, data);
	static public function createComment(data:String):Xml return leaf(Comment, data);
	static public function createDocType(data:String):Xml return leaf(DocType, data);
	static public function createProcessingInstruction(data:String):Xml return leaf(ProcessingInstruction, data);
	static public function createDocument():Xml return new Xml(Document);

	function needElement() if (nodeType != Element) throw 'Bad node type, expected Element but found $nodeType';
	function needChildren() if (nodeType != Document && nodeType != Element) throw 'Bad node type, expected Element or Document but found $nodeType';
	function needValue() if (nodeType == Document || nodeType == Element) throw 'Bad node type, unexpected $nodeType';

	function get_nodeName() {
		needElement();
		return nodeName;
	}
	function set_nodeName(v) {
		needElement();
		return nodeName = v;
	}
	function get_nodeValue() {
		needValue();
		return nodeValue;
	}
	function set_nodeValue(v) {
		needValue();
		return nodeValue = v;
	}

	public function get(att:String):String {
		needElement();
		return attributeMap[att];
	}
	public function set(att:String, value:String):Void {
		needElement();
		attributeMap.set(att, value);
	}
	public function remove(att:String):Void {
		needElement();
		attributeMap.remove(att);
	}
	public function exists(att:String):Bool {
		needElement();
		return attributeMap.exists(att);
	}
	public function attributes():Iterator<String> {
		needElement();
		return attributeMap.keys();
	}
	public function iterator():Iterator<Xml> {
		needChildren();
		return children.iterator();
	}
	public function elements():Iterator<Xml> {
		needChildren();
		return [for (c in children) if (c.nodeType == Element) c].iterator();
	}
	public function elementsNamed(name:String):Iterator<Xml> {
		needChildren();
		return [for (c in children) if (c.nodeType == Element && c.nodeName == name) c].iterator();
	}
	public function firstChild():Xml {
		needChildren();
		return children[0];
	}
	public function firstElement():Xml {
		needChildren();
		for (c in children) if (c.nodeType == Element) return c;
		return null;
	}
	public function addChild(x:Xml):Void {
		needChildren();
		insertAt(x, children.length);
	}
	public function insertChild(x:Xml, pos:Int):Void insertAt(x, pos);
	function insertAt(x:Xml, pos:Int) {
		needChildren();
		if (x.parent != null) x.parent.removeChild(x);
		children.insert(pos, x);
		x.parent = this;
	}
	public function removeChild(x:Xml):Bool {
		needChildren();
		if (!children.remove(x)) return false;
		x.parent = null;
		return true;
	}
	public function toString():String return haxe.xml.Printer.print(this);
}
