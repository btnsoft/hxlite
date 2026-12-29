package haxe.xml;

class Printer {
	final out = new StringBuf();
	final pretty:Bool;

	static public function print(xml:Xml, ?pretty = false) {
		var p = new Printer(pretty);
		p.node(xml, "");
		return p.out.toString();
	}

	function new(pretty) this.pretty = pretty;

	function line() if (pretty) out.add("\n");

	function node(x:Xml, tabs:String) {
		inline function boxed(open:String, close:String, ind:String) {
			if (pretty) out.add(ind);
			out.add(open);
			out.add(x.nodeValue);
			out.add(close);
			line();
		}
		switch x.nodeType {
			case CData: boxed("<![CDATA[", "]]>", tabs);
			case Comment:
				var text = x.nodeValue;
				text = ~/[\n\r\t]+/g.replace(text, "");
				if (pretty) out.add(tabs);
				out.add("<!--" + StringTools.trim("x" + text + "x").substring(1, text.length + 1) + "-->");
				line();
			case Document: for (c in x) node(c, tabs);
			case Element: element(x, tabs);
			case PCData:
				var text = x.nodeValue;
				if (text.length != 0) {
					if (pretty) out.add(tabs);
					out.add(StringTools.htmlEscape(text));
					line();
				}
			case ProcessingInstruction: boxed("<?", "?>", "");
			case DocType: boxed("<!DOCTYPE ", ">", "");
		}
	}

	function element(x:Xml, tabs:String) {
		if (pretty) out.add(tabs);
		out.add("<" + x.nodeName);
		for (a in x.attributes()) out.add(' $a="' + StringTools.htmlEscape(x.get(a), true) + '"');
		if (!hasContent(x)) {
			out.add("/>");
			line();
			return;
		}
		out.add(">");
		line();
		for (c in x) node(c, pretty ? tabs + "\t" : tabs);
		if (pretty) out.add(tabs);
		out.add("</" + x.nodeName + ">");
		line();
	}

	static function hasContent(x:Xml) {
		for (c in x)
			switch c.nodeType {
				case Element | PCData: return true;
				case CData | Comment: if (StringTools.ltrim(c.nodeValue).length != 0) return true;
				case _:
			}
		return false;
	}
}
