class Main {
	static function main() {
		try throw (try "x" catch (e:Dynamic) "y" + e) catch (e:Dynamic) trace(e);
		try throw (true ? (try "x" catch (e:Dynamic) "z" + e) : "w") catch (e:Dynamic) trace(e);
		try throw switch 1 { case 1: try "x" catch (e:Dynamic) "y" + e; default: "w"; } catch (e:Dynamic) trace(e);
		try throw (try (try "x" catch (e:Dynamic) "y" + e) catch (e:Dynamic) "z" + e) catch (e:Dynamic) trace(e);
		try throw "p" + (try "x" catch (e:Dynamic) "z" + e) catch (e:Dynamic) trace(e);
		try throw (try "x" catch (e:Int) "y" + e) catch (e:Dynamic) trace(e);
	}
}
