class Main { 
	static function rt(v:Dynamic) { var u:Dynamic = v; return u; }
	static function main() { var r = rt({a: 1}); trace(r.a); $type(rt); trace(rt(["a" => 1])["a"]); }
}
