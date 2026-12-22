package com.appcloner.fixture;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

public class FixtureActivity extends Activity {
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setBackgroundColor(0xfff2f4f8);
        TextView title = new TextView(this);
        title.setText("Offline Dock Padding Fixture");
        title.setTextSize(24);
        title.setGravity(Gravity.CENTER);
        layout.addView(title, new LinearLayout.LayoutParams(-1, 0, 1));
        Button bottom = new Button(this);
        bottom.setText("BOTTOM CONTROL");
        layout.addView(bottom, new LinearLayout.LayoutParams(-1, 100));
        setContentView(layout);
    }
    @Override public void onResume() {
        super.onResume();
    }
}
