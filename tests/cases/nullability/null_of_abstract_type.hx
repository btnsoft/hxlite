abstract A(Array<Int>) from Array<Int> { public var f(get, never):Int; inline function get_f() return this[0]; @:op(A == B) static inline function eq(a:A, b:A):Bool return a.f == b.f; @:op(A < B) static inline function lt(a:A, b:A):Bool return a.f < b.f; }
class Main { static function main() {
var one:A = [1]; var nul:A = null;
trace(try "" + (nul == one) catch (e) "! " + e.message);
trace(try "" + ((null : A) == one) catch (e) "! " + e.message);
trace(try "" + (one == (null : A)) catch (e) "! " + e.message);
trace(try "" + (one == null) catch (e) "! " + e.message);
trace(try "" + (null == one) catch (e) "! " + e.message);
trace(try "" + (nul == null) catch (e) "! " + e.message);
trace(try "" + ((null : A) == null) catch (e) "! " + e.message);
trace(try "" + ((null : A) < one) catch (e) "! " + e.message);
trace(try "" + (one != null) catch (e) "! " + e.message);
} }
