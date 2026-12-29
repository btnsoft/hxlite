class Main {
	static function main() {
		for (s in ["", " ", "<a/>&#65;", "&#65;", "<a/>&#65;b", "<a>x&amp;</a>", "<a>&amp;", "<a/>&am", "&", "< a/>", "<\n a >x</ a >", "</a>", "< / a>", "<", "< ", "<a", "<a ", "<a b", "<a b=", "<a b='", "<a b='1'", "<a b='&", "<a b='1' b='2'/>", "<a></b>", "<a></a", "<a></", "<a/", "<a/ >",
			"<!DOCTYPE", "<!DOCTYPE>", "<!DOCTYPE a>", "<!doctype a [<!b>]>", "<!DOCTYPE a [", "<!DOC>", "<![CDATA[", "<![CDATA[x]]>", "<![CDAT", "<![cdata[]]>", "<!--", "<!-- a -->", "<!-a>", "<!", "<?", "<?a?>", "<?a", "a<b>c</b>d", "<a>\n<b/></a>\n", "<é/>", "<a é='1'/>", "&lt;&foo;&#x41;", "<a b=\"<>&quot;'\"/>"])
			for (strict in [false, true])
				Sys.println(haxe.Json.stringify(s) + " " + (try haxe.Json.stringify(haxe.xml.Parser.parse(s, strict).toString()) catch (e:haxe.xml.Parser.XmlParserException) "EXC " + e.toString()
					+ " " + e.position catch (e) "EXC2 " + e.message));
		var x = Xml.parse("<a><b/><c/></a>").firstElement();
		x.insertChild(Xml.createElement("z"), -2);
		x.insertChild(Xml.createElement("y"), 99);
		x.addChild(x.firstElement());
		trace(x);
		trace(try { Xml.createPCData("a").addChild(x); ""; } catch (e) e.message);
	}
}

