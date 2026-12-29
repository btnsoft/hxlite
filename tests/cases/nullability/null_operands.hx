class Main { 
static function b(f:Float) { var y = haxe.io.Bytes.alloc(8); y.setDouble(0, f); return y.toHex(); }
static function t(f:()->Any) trace(try Std.string(f()) catch (e) "! " + e.message);
static function main() { var z = 0.0, inf = Math.POSITIVE_INFINITY, zi = 0;
var n:Null<Int> = null, f:Null<Float> = null, y = haxe.io.Bytes.alloc(8);
t(() -> { y.setUInt16(0, n); 0; }); t(() -> { y.setInt32(0, n); 0; }); t(() -> { y.setInt32(n, 1); 0; }); t(() -> y.getInt32(n)); t(() -> { y.setFloat(0, f); 0; }); t(() -> { y.setFloat(n, 1); 0; }); t(() -> { y.setDouble(0, f); 0; }); t(() -> { y.setDouble(n, 1); 0; }); t(() -> y.getFloat(n)); t(() -> y.getDouble(n));
t(() -> y.sub(n, 1)); t(() -> y.sub(1, n)); t(() -> y.sub(n, n)); t(() -> { y.fill(n, 1, 1); 0; }); t(() -> { y.fill(0, n, 1); 0; }); t(() -> { y.fill(0, 1, n); 0; }); t(() -> { y.blit(n, y, 0, 1); 0; }); t(() -> { y.blit(0, null, 0, 1); 0; }); t(() -> { y.blit(0, y, n, 1); 0; }); t(() -> { y.blit(0, y, 0, n); 0; }); t(() -> y.getString(n, 1)); t(() -> y.getString(0, n)); t(() -> y.compare(null)); t(() -> haxe.io.Bytes.alloc(n)); t(() -> haxe.io.Bytes.ofString(null)); t(() -> haxe.io.Bytes.ofHex(null)); t(() -> y.get(n)); t(() -> { y.set(n, 1); 0; }); t(() -> { y.set(1, n); 0; }); t(() -> { y.setInt64(0, null); 0; }); t(() -> y.getInt64(n)); t(() -> { y.setInt64(n, haxe.Int64.ofInt(1)); 0; });
t(() -> haxe.io.Bytes.ofData(null));
t(() -> inf % f); t(() -> f % 2.0); t(() -> 2 % n); t(() -> n % 2); t(() -> 1.5 % f); t(() -> Math.isNaN(f)); t(() -> Math.floor(f)); t(() -> Math.pow(f, 1)); t(() -> n >> 1); t(() -> 1 << n); t(() -> ~n); t(() -> -n); t(() -> -f); t(() -> n - 1); t(() -> 1.5 * n); t(() -> 1 / n); t(() -> n + 1); t(() -> 1 + f); t(() -> f < 1); t(() -> n >= 1); t(() -> 1 & n); t(() -> n ^ 1); t(() -> 1 >>> n); t(() -> n++); t(() -> n -= 1);
t(() -> haxe.Int64.ofInt(n)); t(() -> haxe.Int64.fromFloat(f)); t(() -> haxe.Int64.toStr(null)); t(() -> haxe.Int64.ofInt(1) + n);
} }
