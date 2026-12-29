class Main {
	static function main() {
		Sys.println(M.type((null : {function f(a:Int, ?b:Int):Void;})));
		Sys.println(M.type((null : {function f(?b:Null<Int>):Void;})));
		Sys.println(M.type((null : (a:Int, ?b:Int) -> Void)));
		Sys.println(M.type(function(?a:Int) {}));
	}
}
