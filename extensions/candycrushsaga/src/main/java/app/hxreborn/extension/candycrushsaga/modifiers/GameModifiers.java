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

import java.lang.ref.WeakReference;

import android.app.Activity;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Typeface;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.TextView;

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
	 * Shows the patch's own "+N" overlay (a game-style starburst), drawn by the
	 * patch itself - no game hooks, so it appears every level, offline and
	 * online. Called from native code (moveLimit) via a JNI upcall; posts to
	 * the UI thread and does nothing if the Activity is gone.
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
		final FrameLayout pop = new FrameLayout(activity);
		FrameLayout.LayoutParams popParams = new FrameLayout.LayoutParams(
				ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
		popParams.gravity = Gravity.CENTER;
		pop.setLayoutParams(popParams);
		float density = activity.getResources().getDisplayMetrics().density;
		int burstSize = (int) (220 * density);
		StarburstView burst = new StarburstView(activity);
		burst.setLayoutParams(new FrameLayout.LayoutParams(burstSize, burstSize));
		pop.addView(burst);
		TextView label = new TextView(activity);
		label.setText("+" + amount);
		label.setTextSize(TypedValue.COMPLEX_UNIT_SP, 56);
		label.setTypeface(Typeface.DEFAULT_BOLD);
		label.setTextColor(Color.WHITE);
		label.setShadowLayer(8f, 0f, 3f, Color.BLACK);
		FrameLayout.LayoutParams labelParams = new FrameLayout.LayoutParams(
				ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT);
		labelParams.gravity = Gravity.CENTER;
		label.setLayoutParams(labelParams);
		pop.addView(label);
		root.addView(pop);
		decor.addView(root);
		// Pop in, hold while the delayed add lands (~1200 ms), fade out, remove.
		pop.setScaleX(0.5f);
		pop.setScaleY(0.5f);
		pop.setAlpha(0f);
		pop.animate().scaleX(1f).scaleY(1f).alpha(1f).setDuration(300).start();
		pop.postDelayed(new Runnable() {
			@Override
			public void run() {
				pop.animate().alpha(0f).setDuration(400).withEndAction(new Runnable() {
					@Override
					public void run() {
						decor.removeView(root);
					}
				}).start();
			}
		}, 1200);
	}

	private static void runOnGameThread(Activity current, Runnable runnable) {
	}

	private static native int activate(int features);

	/** Yellow starburst drawn behind the "+N" label, like the game's own popup. */
	private static final class StarburstView extends View {
		private final Paint fill = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Paint stroke = new Paint(Paint.ANTI_ALIAS_FLAG);
		private final Path path = new Path();

		StarburstView(Context context) {
			super(context);
			this.fill.setColor(0xFFFFC107);
			this.fill.setStyle(Paint.Style.FILL);
			this.stroke.setColor(0xFFF57F17);
			this.stroke.setStyle(Paint.Style.STROKE);
			this.stroke.setStrokeWidth(6f);
		}

		@Override
		protected void onDraw(Canvas canvas) {
			super.onDraw(canvas);
			int width = getWidth();
			int height = getHeight();
			float cx = width / 2f;
			float cy = height / 2f;
			float outer = Math.min(width, height) / 2f;
			float inner = outer * 0.72f;
			int points = 12;
			this.path.reset();
			for (int i = 0; i < points * 2; i++) {
				float radius = (i % 2 == 0) ? outer : inner;
				double angle = Math.PI * i / points - Math.PI / 2;
				float x = cx + (float) (radius * Math.cos(angle));
				float y = cy + (float) (radius * Math.sin(angle));
				if (i == 0) {
					this.path.moveTo(x, y);
				} else {
					this.path.lineTo(x, y);
				}
			}
			this.path.close();
			canvas.drawPath(this.path, this.fill);
			canvas.drawPath(this.path, this.stroke);
		}
	}

}
