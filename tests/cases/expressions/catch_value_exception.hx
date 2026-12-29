import haxe.Exception; import haxe.ValueException;
class My extends ValueException {} class Oth extends Exception {}
class Main { 
 static function thr(i:Int):Dynamic return switch i { case 0: new ValueException(5); case 1: new ValueException("s"); case 2: new My(6); case 3: new Oth("o"); case 4: 5; case _: "raw"; }
 static function main() { for (i in 0...6) {
  try { try throw thr(i) catch (e:Int) trace(i, "Int", e); } catch (z:Dynamic) trace(i, "esc", Std.string(z), Type.typeof(z));
  try { try throw thr(i) catch (e:String) trace(i, "Str", e); } catch (z:Dynamic) trace(i, "esc", Std.string(z), Type.typeof(z));
  try { try throw thr(i) catch (e:ValueException) trace(i, "VE", e.value, Type.typeof(e)); } catch (z:Dynamic) trace(i, "esc", Std.string(z), Type.typeof(z));
  try { try throw thr(i) catch (e:Exception) trace(i, "Ex", e.message, Type.typeof(e)); } catch (z:Dynamic) trace(i, "esc", Std.string(z), Type.typeof(z));
  try { try throw thr(i) catch (e:My) trace(i, "My", e.message); } catch (z:Dynamic) trace(i, "esc", Std.string(z), Type.typeof(z));
  try { try throw thr(i) catch (e:Oth) trace(i, "Oth", e.message); } catch (z:Dynamic) trace(i, "esc", Std.string(z), Type.typeof(z));
  try { try throw thr(i) catch (e:String) trace(i, "Str", e) catch (e:Exception) trace(i, "Ex2", e.message); } catch (z:Dynamic) trace(i, "esc", Std.string(z), Type.typeof(z));
  try { try throw thr(i) catch (e:Int) trace(i, "Int", e) catch (e:Dynamic) trace(i, "Dyn", Type.typeof(e)); } catch (z:Dynamic) trace(i, "esc", Std.string(z), Type.typeof(z));
 }
  try throw new ValueException(5) catch (e:Dynamic) trace(Type.typeof(e));
  try throw new ValueException(5) catch (e:Int) trace("int");
  try { var v = new ValueException(5); throw v; } catch (e:Dynamic) trace(Type.typeof(e));
  try { var v:Exception = new ValueException(5); throw v; } catch (e:Dynamic) trace(Type.typeof(e));
  try { var v:Any = new ValueException(5); throw v; } catch (e:Dynamic) trace(Type.typeof(e));
  try { throw new My(5); } catch (e:Dynamic) trace(Type.typeof(e));
  try { throw new Oth("x"); } catch (e:Dynamic) trace(Type.typeof(e));
 } }
