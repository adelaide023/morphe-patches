/*
 * Copyright (C) 2026 hxreborn
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, version 3.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 *
 * Additional term under GPLv3 Section 7(b): When conveying this material
 * or modified versions, preserve this notice and credit hxreborn for this
 * material in any Appropriate Legal Notices displayed by works containing it.
 */
package app.hxreborn.extension.candycrushsaga.modifiers;

import java.io.IOException;
import java.io.OutputStream;
import java.lang.ref.WeakReference;
import java.nio.charset.StandardCharsets;

import android.animation.ValueAnimator;
import android.app.Activity;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.MediaStore;
import android.util.Log;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.animation.OvershootInterpolator;
import android.widget.FrameLayout;

import app.hxreborn.extension.candycrushsaga.boosters.Boosters;

@SuppressWarnings("unused")
public final class GameModifiers {

	private static final int MAX_ATTEMPTS = 12;

	private static final int UNLOCK_SLOTS = 1;

	private static final int ADD_MOVES = 2;

	private static final int VALIDATION_REJECTED = -1;

	private static final int RECOVERY_PENDING = -2;

	private static final int ACTIVATION_ROLLED_BACK = -3;

	private static final GameModifiers INSTANCE = new GameModifiers();

	private static final String DIAG_LOG_NAME = "hxCandyCrush.log";

	private static final String DIAG_LOG_MIME_TYPE = "text/plain";

	private static final int DIAG_LOG_MAX_LINES = 50000;

	private static final long DIAG_LOG_FLUSH_INTERVAL_MS = 500;

	private static final StringBuilder DIAG_LOG_BUFFER = new StringBuilder();

	private static Uri diagLogUri;

	private static int diagLogLines;

	private static long diagLogLastFlushMs;

	private static boolean diagLogHeaderWritten;

	private final int features;

	private WeakReference<Activity> activity = new WeakReference<>(null);

	private boolean queued;

	private boolean finished;

	private boolean recovering;

	private int attempts;

	private GameModifiers() {
		this.features = (slotsEnabled() ? UNLOCK_SLOTS : 0) | (extraMovesEnabled() ? ADD_MOVES : 0);
	}

	private static boolean slotsEnabled() {
		return false;
	}

	private static boolean extraMovesEnabled() {
		return false;
	}

	public static void onNativeHandle(Activity current, long handle) {
		synchronized (INSTANCE) {
			if (handle == 0) {
				if (INSTANCE.activity.get() == current) {
					INSTANCE.activity.clear();
				}
				return;
			}
			INSTANCE.activity = new WeakReference<>(current);
		}
		INSTANCE.schedule();
	}

	public static void onResponse(long requestId, boolean open) {
		if (!open) {
			INSTANCE.schedule();
		}
	}

	/**
	 * Shows the patch's own "+N" overlay (a game-style yellow arrow with
	 * twinkling sparkles, like the game's own +1 popup), drawn by the patch
	 * itself - no game hooks, so it appears every level, offline and online.
	 * Called from native code (the delayed popup thread) via a JNI upcall;
	 * posts to the UI thread and does nothing if the Activity is gone.
	 * v1.3.3: the arrow pops out from the big centre candy (it starts tiny
	 * at the board centre and grows + slides to the right side, like the
	 * user asked) and is smaller than v1.3.2 (which was ~34% of the screen
	 * and cut off at the right edge). The pop itself is the game's own
	 * mechanism - an elastic scale pop (0.01 -> 1.0) with sparkles, and the
	 * counter ticks after the popup disappears (see POPUP-APPCODE.md: the
	 * game's +1 never actually travels from a candy; the centre origin is
	 * the user's requested interpretation, the elastic pop / sparkles /
	 * shrink / dark-red outline are the game's real behaviour).
	 *
	 * @param amount the number of extra moves to show
	 */
	public static void showExtraMovesPopup(int amount) {
		final Activity current = INSTANCE.activity.get();
		if (current == null || current.isFinishing() || current.isDestroyed()) {
			return;
		}
		current.runOnUiThread(new Runnable() {
			@Override
			public void run() {
				Activity activity = INSTANCE.activity.get();
				if (activity == null || activity.isFinishing() || activity.isDestroyed()) {
					return;
				}
				showOverlay(activity, amount);
			}
		});
	}



	/**
	 * Appends one diagnostic log line to the Downloads copy of the
	 * diagnostic log (v1.4.2). The game's manifest declares NO storage
	 * permission and targets API 37, so the native code cannot fopen()
	 * Downloads directly (scoped storage: EACCES); the log is written
	 * here instead, via MediaStore, which needs no permission for the
	 * app's own files (API 29+). Lines accumulate in a buffer (capped
	 * at 50,000) and the file is rewritten at most once per 500 ms, so
	 * a burst of map lookups does not stall the game thread on binder
	 * I/O. Called from native code via a JNI upcall (same bridge as
	 * showExtraMovesPopup). Returns true when the line is buffered
	 * (and the file was flushed or is due to flush); false when
	 * Downloads is unavailable (no Activity, pre-Q device, MediaStore
	 * failure) - the native side then falls back to the app's own
	 * files dir.
	 *
	 * @param line the timestamped diagnostic line (without newline)
	 * @return true when the line is buffered for Downloads
	 */
	public static synchronized boolean appendDiagLog(String line) {
		if (line == null) {
			return false;
		}
		if (diagLogLines >= DIAG_LOG_MAX_LINES) {
			return true;
		}
		Activity current = INSTANCE.activity.get();
		if (current == null || current.isFinishing() || current.isDestroyed()) {
			return false;
		}
		if (!diagLogHeaderWritten) {
			DIAG_LOG_BUFFER.append("=== hxCandyCrush diagnostic log ===\n");
			DIAG_LOG_BUFFER.append("=== file: Downloads/hxCandyCrush.log (MediaStore) ===\n");
			DIAG_LOG_BUFFER.append("=== tag: hxCandyCrush (logcat) ===\n");
			diagLogHeaderWritten = true;
		}
		DIAG_LOG_BUFFER.append(line).append('\n');
		diagLogLines++;
		long now = System.currentTimeMillis();
		if (diagLogLastFlushMs == 0 || now - diagLogLastFlushMs >= DIAG_LOG_FLUSH_INTERVAL_MS) {
			if (flushDiagLog(current)) {
				diagLogLastFlushMs = now;
			} else {
				return false;
			}
		}
		return true;
	}



	private void schedule() {
		Activity current;
		synchronized (this) {
			current = this.activity.get();
			if (this.finished || this.queued || current == null || current.isFinishing() || current.isDestroyed()) {
				return;
			}
			this.queued = true;
		}
		try {
			runOnGameThread(current, () -> activateModifiers(current));
		} catch (LinkageError | RuntimeException ex) {
			synchronized (this) {
				this.queued = false;
				this.finished = !this.recovering;
			}
			Log.w(Boosters.LOG_TAG, "Game modifier scheduling failed");
		}
	}

	private synchronized void activateModifiers(Activity current) {
		this.queued = false;
		if (this.activity.get() != current || current.isFinishing() || current.isDestroyed() || this.finished) {
			return;
		}
		if (!this.recovering && ++this.attempts > MAX_ATTEMPTS) {
			this.finished = true;
			Log.w(Boosters.LOG_TAG, "Game modifier activation limit reached, limit=" + MAX_ATTEMPTS);
			return;
		}
		try {
			System.loadLibrary("ccsmodifiers");
			int result = activate(this.features);
			recordActivation(result);
		} catch (LinkageError | SecurityException ex) {
			this.finished = !this.recovering;
			Log.w(Boosters.LOG_TAG, "Game modifier activation failed");
		}
	}

	private void recordActivation(int result) {
		this.finished = result != 0 && result != RECOVERY_PENDING;
		if (result == RECOVERY_PENDING && !this.recovering) {
			Log.w(Boosters.LOG_TAG, "Game modifier recovery pending, redirects or permissions remain changed");
		} else if (result == ACTIVATION_ROLLED_BACK) {
			Log.w(Boosters.LOG_TAG, "Game modifier activation rolled back, pointers and permissions restored");
		} else if (result == VALIDATION_REJECTED) {
			Log.w(Boosters.LOG_TAG, "Game modifier library validation failed");
		}
		this.recovering = result == RECOVERY_PENDING;
	}

	private static void showOverlay(Activity activity, int amount) {
		final ViewGroup decor = (ViewGroup) activity.getWindow().getDecorView();
		final FrameLayout root = new FrameLayout(activity);
		root.setLayoutParams(new FrameLayout.LayoutParams(
				ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));
		float density = activity.getResources().getDisplayMetrics().density;
		int screenWidth = activity.getResources().getDisplayMetrics().widthPixels;
		int screenHeight = activity.getResources().getDisplayMetrics().heightPixels;
		// Smaller arrow than v1.3.2 (300 dp was ~34% of the screen and cut
		// off at the right edge; the game's +1 badge is ~12% of the screen
		// for two digits, so ~180 dp is ~20% for "+105") - fully on-screen,
		// never overlapping the big intro candy bag in the centre.
		int popWidth = (int) (180 * density);
		int popHeight = (int) (120 * density);
		final PopupView pop = new PopupView(activity, amount);
		FrameLayout.LayoutParams popParams = new FrameLayout.LayoutParams(popWidth, popHeight);
		// Final spot: right side of the board, ~44% height - where the
		// game's own +1 popup consistently appears (level 8633 frames:
		// centre ~73% width, ~44% height). The board's exact position
		// varies by level, so this screen-relative spot is the best match.
		popParams.gravity = Gravity.TOP | Gravity.LEFT;
		popParams.leftMargin = (int) (0.73f * screenWidth - popWidth / 2f);
		popParams.topMargin = (int) (0.44f * screenHeight - popHeight / 2f);
		pop.setLayoutParams(popParams);
		root.addView(pop);
		// Sparkle burst at the big centre candy (the pop-out origin, ~50%
		// width, ~44% height) - the arrow visibly emerges from it.
		int burstSize = (int) (140 * density);
		final SparkleBurstView burst = new SparkleBurstView(activity);
		FrameLayout.LayoutParams burstParams = new FrameLayout.LayoutParams(burstSize, burstSize);
		burstParams.gravity = Gravity.TOP | Gravity.LEFT;
		burstParams.leftMargin = (int) (0.50f * screenWidth - burstSize / 2f);
		burstParams.topMargin = (int) (0.44f * screenHeight - burstSize / 2f);
		burst.setLayoutParams(burstParams);
		root.addView(burst);
		decor.addView(root);
		// Pop out from the big centre candy: the arrow starts tiny at the
		// centre (translationX pulls its centre to ~50% width) and pops to
		// full size with an elastic overshoot while sliding to the right
		// side - the game's own pop is an elastic scale (0.01 -> 1.0, see
		// POPUP-APPCODE.md), and the centre origin is what the user asked
		// for. Sparkles twinkle around the arrow, it holds, then shrinks
		// away (the game's disappear is a shrink, not a fade). The delayed
		// add lands ~1500 ms after the upcall, just after the popup is
		// gone, so the counter ticks after the popup - like the game's
		// AddExtraMoves at timeline end. Total ~1.35 s.
		final float startOffsetX = (0.50f - 0.73f) * screenWidth;
		pop.setTranslationX(startOffsetX);
		pop.setScaleX(0.01f);
		pop.setScaleY(0.01f);
		pop.setAlpha(0f);
		pop.animate().translationX(0f).scaleX(1f).scaleY(1f).alpha(1f).setDuration(350)
				.setInterpolator(new OvershootInterpolator(2.0f)).start();
		burst.setScaleX(0.5f);
		burst.setScaleY(0.5f);
		burst.setAlpha(1f);
		burst.animate().scaleX(1.5f).scaleY(1.5f).alpha(0f).setDuration(600).start();
		final ValueAnimator twinkle = ValueAnimator.ofFloat(0f, 1f);
		twinkle.setDuration(500);
		twinkle.setRepeatCount(2);
		twinkle.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
			@Override
			public void onAnimationUpdate(ValueAnimator animation) {
				pop.setSparklePhase((Float) animation.getAnimatedValue());
			}
		});
		twinkle.start();
		pop.postDelayed(new Runnable() {
			@Override
			public void run() {
				twinkle.cancel();
				pop.animate().scaleX(0.1f).scaleY(0.1f).alpha(0f).setDuration(300).withEndAction(new Runnable() {
					@Override
					public void run() {
						decor.removeView(root);
					}
				}).start();
			}
		}, 1050);
	}

	/**
	 * Rewrites the whole Downloads log file from the buffer (MediaStore
	 * has no append mode). Re-inserts a fresh entry when the stored Uri
	 * is gone (e.g. the user deleted the file). Returns false on any
	 * failure; the caller then falls back to the app's own files dir.
	 */
	private static boolean flushDiagLog(Context context) {
		ContentResolver resolver = context.getContentResolver();
		if (resolver == null) {
			return false;
		}
		if (diagLogUri == null) {
			if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
				return false;
			}
			ContentValues values = new ContentValues();
			values.put(MediaStore.Downloads.DISPLAY_NAME, DIAG_LOG_NAME);
			values.put(MediaStore.Downloads.MIME_TYPE, DIAG_LOG_MIME_TYPE);
			values.put(MediaStore.Downloads.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS);
			diagLogUri = resolver.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, values);
			if (diagLogUri == null) {
				return false;
			}
		}
		try (OutputStream out = resolver.openOutputStream(diagLogUri, "wt")) {
			if (out == null) {
				diagLogUri = null;
				return false;
			}
			out.write(DIAG_LOG_BUFFER.toString().getBytes(StandardCharsets.UTF_8));
			out.flush();
			return true;
		} catch (IOException | SecurityException | IllegalArgumentException ex) {
			Log.w(Boosters.LOG_TAG, "Diagnostic log Downloads write failed");
			diagLogUri = null;
			return false;
		}
	}

	private static void runOnGameThread(Activity current, Runnable runnable) {
	}

	private static native int activate(int features);

	/** Yellow right-pointing arrow with "+N" and twinkling sparkles, drawn to match the game's own +1 popup. */
	private static final class PopupView extends View {
		// x, y (fractions of the view), size in dp, pink (1) or white (0), twinkle phase offset.
		private static final float[][] SPARKLES = {
			{0.08f, 0.18f, 14f, 0f, 0.0f},
			{0.22f, 0.06f, 10f, 1f, 0.3f},
			{0.34f, 0.16f, 12f, 0f, 0.6f},
			{0.04f, 0.44f, 12f, 1f, 0.9f},
			{0.16f, 0.36f, 9f, 0f, 0.2f},
			{0.30f, 0.54f, 11f, 1f, 0.5f},
			{0.10f, 0.72f, 13f, 0f, 0.8f},
			{0.26f, 0.86f, 10f, 1f, 0.1f},
			{0.44f, 0.90f, 9f, 0f, 0.4f},
			{0.58f, 0.10f, 11f, 1f, 0.7f},
		};

		private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Paint textFill = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Paint textStroke = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Paint sparklePink = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Paint sparkleWhite = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Path path = new Path();
		private final String label;
		private final float density;
		private float arrowLeft;
		private float arrowRight;
		private float arrowTop;
		private float arrowBottom;
		private float arrowMiddle;
		private float arrowPoint;
		private float sparklePhase;

		PopupView(Context context, int amount) {
			super(context);
			this.label = "+" + amount;
			this.density = context.getResources().getDisplayMetrics().density;
			float scaledDensity = context.getResources().getDisplayMetrics().scaledDensity;
			this.fill.setColor(0xFFFFC107);
			this.fill.setStyle(Paint.Style.FILL);
			this.stroke.setColor(0xFFF57F17);
			this.stroke.setStyle(Paint.Style.STROKE);
			this.stroke.setStrokeWidth(4f * this.density);
			this.stroke.setStrokeJoin(Paint.Join.ROUND);
			this.textFill.setColor(Color.WHITE);
			this.textFill.setStyle(Paint.Style.FILL);
			this.textFill.setTypeface(Typeface.DEFAULT_BOLD);
			this.textFill.setTextSize(28f * scaledDensity);
			this.textFill.setTextAlign(Paint.Align.CENTER);
			// Dark-red outline, like the game's own digit sprites (the
			// zoomed +1 frame shows white digits with a dark-red outline,
			// NOT orange - v1.3.2's orange outline was wrong; see
			// POPUP-APPCODE.md).
			this.textStroke.setColor(0xFFB71C1C);
			this.textStroke.setStyle(Paint.Style.STROKE);
			this.textStroke.setStrokeWidth(5f * this.density);
			this.textStroke.setStrokeJoin(Paint.Join.ROUND);
			this.textStroke.setTypeface(Typeface.DEFAULT_BOLD);
			this.textStroke.setTextSize(28f * scaledDensity);
			this.textStroke.setTextAlign(Paint.Align.CENTER);
			this.sparklePink.setColor(0xFFF06292);
			this.sparklePink.setStyle(Paint.Style.FILL);
			this.sparkleWhite.setColor(Color.WHITE);
			this.sparkleWhite.setStyle(Paint.Style.FILL);
			this.sparklePhase = 0f;
		}

		@Override
		protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
			super.onSizeChanged(width, height, oldWidth, oldHeight);
			this.arrowLeft = width * 0.40f;
			this.arrowRight = width * 0.98f;
			this.arrowTop = height * 0.28f;
			this.arrowBottom = height * 0.72f;
			this.arrowMiddle = (this.arrowTop + this.arrowBottom) / 2f;
			this.arrowPoint = (this.arrowBottom - this.arrowTop) * 0.55f;
		}

		@Override
		protected void onDraw(Canvas canvas) {
			super.onDraw(canvas);
			this.drawSparkles(canvas);
			this.drawArrow(canvas);
			this.drawLabel(canvas);
		}

		void setSparklePhase(float phase) {
			this.sparklePhase = phase;
			this.invalidate();
		}

		private void drawSparkles(Canvas canvas) {
			float width = getWidth();
			float height = getHeight();
			for (int i = 0; i < SPARKLES.length; i++) {
				float[] sparkle = SPARKLES[i];
				float centreX = sparkle[0] * width;
				float centreY = sparkle[1] * height;
				float outer = sparkle[2] * this.density;
				float inner = outer * 0.28f;
				float twinkle = (float) Math.abs(Math.sin((this.sparklePhase + sparkle[4]) * Math.PI));
				Paint paint = (sparkle[3] == 1f) ? this.sparklePink : this.sparkleWhite;
				paint.setAlpha((int) (255 * (0.35f + 0.65f * twinkle)));
				this.path.reset();
				for (int j = 0; j < 8; j++) {
					float radius = (j % 2 == 0) ? outer : inner;
					double angle = Math.PI * j / 4 - Math.PI / 2;
					float x = centreX + (float) (radius * Math.cos(angle));
					float y = centreY + (float) (radius * Math.sin(angle));
					if (j == 0) {
						this.path.moveTo(x, y);
					} else {
						this.path.lineTo(x, y);
					}
				}
				this.path.close();
				canvas.drawPath(this.path, paint);
			}
		}

		private void drawArrow(Canvas canvas) {
			float notch = (this.arrowBottom - this.arrowTop) * 0.18f;
			this.path.reset();
			this.path.moveTo(this.arrowLeft, this.arrowTop);
			this.path.lineTo(this.arrowRight - this.arrowPoint, this.arrowTop);
			this.path.lineTo(this.arrowRight, this.arrowMiddle);
			this.path.lineTo(this.arrowRight - this.arrowPoint, this.arrowBottom);
			this.path.lineTo(this.arrowLeft, this.arrowBottom);
			this.path.lineTo(this.arrowLeft + notch, this.arrowMiddle);
			this.path.close();
			canvas.drawPath(this.path, this.fill);
			canvas.drawPath(this.path, this.stroke);
		}

		private void drawLabel(Canvas canvas) {
			float centreX = (this.arrowLeft + this.arrowRight - this.arrowPoint) / 2f;
			Paint.FontMetrics metrics = this.textFill.getFontMetrics();
			float baseline = this.arrowMiddle - (metrics.ascent + metrics.descent) / 2f;
			canvas.drawText(this.label, centreX, baseline, this.textStroke);
			canvas.drawText(this.label, centreX, baseline, this.textFill);
		}
	}

	/**
	 * A burst of pink/white 4-point stars, shown at the pop-out origin (the
	 * big centre candy) while the "+105" arrow emerges from it. Scales up
	 * and fades out over ~600 ms (driven by a ViewPropertyAnimator in
	 * showOverlay); removed with the overlay root when the popup is gone.
	 */
	private static final class SparkleBurstView extends View {
		// x, y (fractions of the view), outer size (dp), pink (1) or white (0).
		private static final float[][] STARS = {
			{0.50f, 0.50f, 16f, 0f},
			{0.30f, 0.35f, 12f, 1f},
			{0.70f, 0.35f, 12f, 0f},
			{0.25f, 0.60f, 10f, 1f},
			{0.75f, 0.60f, 10f, 0f},
			{0.50f, 0.20f, 11f, 1f},
			{0.50f, 0.80f, 11f, 0f},
			{0.15f, 0.50f, 9f, 1f},
			{0.85f, 0.50f, 9f, 0f},
		};

		private final Paint sparklePink = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Paint sparkleWhite = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Path path = new Path();
		private final float density;

		SparkleBurstView(Context context) {
			super(context);
			this.density = context.getResources().getDisplayMetrics().density;
			this.sparklePink.setColor(0xFFF06292);
			this.sparklePink.setStyle(Paint.Style.FILL);
			this.sparkleWhite.setColor(Color.WHITE);
			this.sparkleWhite.setStyle(Paint.Style.FILL);
		}

		@Override
		protected void onDraw(Canvas canvas) {
			super.onDraw(canvas);
			float width = getWidth();
			float height = getHeight();
			for (int i = 0; i < STARS.length; i++) {
				float[] star = STARS[i];
				float centreX = star[0] * width;
				float centreY = star[1] * height;
				float outer = star[2] * this.density;
				float inner = outer * 0.28f;
				Paint paint = (star[3] == 1f) ? this.sparklePink : this.sparkleWhite;
				this.path.reset();
				for (int j = 0; j < 8; j++) {
					float radius = (j % 2 == 0) ? outer : inner;
					double angle = Math.PI * j / 4 - Math.PI / 2;
					float x = centreX + (float) (radius * Math.cos(angle));
					float y = centreY + (float) (radius * Math.sin(angle));
					if (j == 0) {
						this.path.moveTo(x, y);
					} else {
						this.path.lineTo(x, y);
					}
				}
				this.path.close();
				canvas.drawPath(this.path, paint);
			}
		}
	}

}
