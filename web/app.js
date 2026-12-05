(() => {
  'use strict';

  const BROWSER_TID = 'NPXS20102';
  const TOKEN_KEY = 'ps4guard_token';
  const LANG_KEY = 'ps4guard_lang';

  const I18N = {
    ar: {
      login_sub: 'أدخل رمز PIN الأدمن للتحكم بجهاز PS4',
      remember_device: 'تذكّر الجلسة على هذا الجهاز',
      login_btn: 'دخول',
      must_rotate_pin: 'يجب تغيير الرمز الافتراضي (1234) قبل تعديل الإعدادات.',
      new_pin_label: 'الرمز الجديد (6 أرقام على الأقل)',
      save_new_pin: 'حفظ الرمز الجديد',
      logout: 'خروج',
      managed_account: 'الحساب المُدار:',
      live_status: 'الحالة المباشرة',
      current_app: 'التطبيق المفتوح الآن',
      console_user: 'المستخدم النشط على PS4',
      daily_usage: 'الاستهلاك اليومي',
      session_usage: 'الجلسة الحالية',
      break_remaining: 'البريك المتبقي',
      quick_controls: 'التحكم الفوري',
      refresh: 'تحديث',
      terminate_now: 'إغلاق التطبيق الآن',
      lock_account: 'قفل الحساب',
      unlock_account: 'فتح قفل الحساب',
      bonus_15: '+15 دقيقة',
      bonus_30: '+30 دقيقة',
      filter_mode_title: 'وضع فلترة التطبيقات',
      blacklist_btn: 'القائمة السوداء (Blacklist)',
      whitelist_btn: 'القائمة البيضاء (Whitelist)',
      blacklist_hint: 'القائمة السوداء: كل الألعاب مسموحة ما عدا التطبيقات المحظورة أدناه.',
      whitelist_hint: 'القائمة البيضاء: كل التطبيقات محظورة تلقائياً ما عدا التطبيقات المسموح بها أدناه (الأدمن والنظام محميان دائماً).',
      web_browser_name: 'متصفح الإنترنت (PS4 Browser)',
      installed_apps: 'التطبيقات والألعاب المثبتة',
      rescan: 'إعادة مسح',
      search_apps: 'ابحث بالاسم أو Title ID...',
      filter_all: 'الكل',
      filter_games: 'ألعاب',
      filter_homebrew: 'هومبرو',
      filter_listed: 'في القائمة',
      manual_tid_label: 'إضافة Title ID يدوياً للقائمة النشطة:',
      add: 'إضافة',
      time_limits_title: 'حدود اللعب والاستراحة',
      daily_limit_min: 'الحد اليومي الكلي (بالدقائق)',
      session_limit_min: 'مدة الجلسة (دقيقة)',
      cooldown_min: 'مدة البريك (دقيقة)',
      fulltime_title: 'الوقت المفتوح (24/7 Full-Time)',
      fulltime_sub: 'السماح باللعب طوال اليوم بدون قيود ساعات الجدول',
      schedule_title: 'جدول أوقات السماح اليومية (Curfew)',
      sched_from: 'مسموح من',
      sched_to: 'حتى الساعة',
      save_time: 'حفظ الإعدادات',
      sync_clock: 'مزامنة ساعة PS4',
      app_timer_title: 'مؤقت سريع للتطبيق المفتوح:',
      app_timer_for: 'مؤقت لـ',
      app_timer_paused: 'متوقف مؤقتاً حتى فتح التطبيق',
      app_timer_set_ok: 'تم تفعيل مؤقت التطبيق',
      app_timer_cancel_ok: 'تم إلغاء مؤقت التطبيق',
      lock_timer_title: 'قفل الحساب بعد مدة:',
      lock_timer_active_label: 'قفل الحساب التلقائي بعد',
      lock_timer_set_ok: 'تم جدولة قفل الحساب',
      lock_timer_cancel_ok: 'تم إلغاء مؤقت القفل',
      cancel: 'إلغاء',
      set_btn: 'تعيين',
      mins_short: 'دقائق',
      used_label: 'مستهلك',
      invalid_minutes: 'أدخل عدد دقائق صحيح (1 - 1440)',
      nav_users: 'الحسابات',
      manage_accounts_btn: 'الحسابات',
      no_managed_hint: 'لا توجد حسابات مُدارة حالياً. أضف حساباً مُداراً من تبويب الحسابات لبدء الرقابة.',
      open_users_tab: 'إدارة الحسابات',
      users_roles_title: 'حسابات PS4 والأدوار',
      users_roles_desc: 'عيّن كل حساب على الجهاز كأدمن (معفى بالكامل) أو مُدار (خاضع للرقابة) أو غير مُعيّن.',
      role_admin: 'أدمن (معفى)',
      role_managed: 'مُدار',
      role_unassigned: 'غير مُعيّن',
      keep_one_admin: 'يجب إبقاء حساب أدمن واحد على الأقل.',
      active_now: 'نشط الآن',
      signed_in: 'مسجّل الدخول',
      global_block_title: 'تطبيقات مقصورة على الأدمن فقط',
      global_block_desc: 'أي Title ID هنا (مثل تطبيق Companion PKG مستقبلاً) يُحظر تلقائياً على جميع الحسابات المُدارة ويبقى مفتوحاً للأدمن دائماً.',
      global_block_empty: 'لا توجد تطبيقات محظورة عالمياً حالياً.',
      setup_welcome: 'إعداد PS4Guard الأولي',
      setup_subtitle: 'تهيئة سريعة في 3 خطوات للبدء بدون إعدادات يدوية',
      setup_step1_title: '1. اختر رمز PIN للأدمن',
      setup_step1_desc: 'يُستخدم هذا الرمز لحماية لوحة التحكم ومنع تعديل السياسات.',
      setup_pin_label: 'رمز PIN (4–32 خانة)',
      setup_pin_confirm: 'تأكيد رمز PIN',
      setup_step2_title: '2. اختر حساب الأدمن (معفى)',
      setup_step2_desc: 'حسابات الأدمن لا تخضع لأي قيود وقت أو حظر تطبيقات أبداً.',
      setup_step3_title: '3. اختر الحسابات المُدارة',
      setup_step3_desc: 'اختر حسابات الأطفال أو الحسابات الخاضعة لحدود اللعب والفلترة (يمكنك تعديلها لاحقاً).',
      next_btn: 'التالي',
      back_btn: 'السابق',
      finish_setup: 'إنهاء وبدء التشغيل',
      pin_too_short: 'رمز PIN يجب أن يكون 4 خانات على الأقل (وليس 1234).',
      pin_mismatch: 'رمزا PIN غير متطابقين.',
      select_one_admin: 'اختر حساب أدمن واحد على الأقل للمتابعة.',
      no_ps4_users: 'لم يتم اكتشاف حسابات PS4 حالياً. اضغط تحديث بعد تسجيل الدخول على الجهاز.',
      no_remaining_users: 'كل الحسابات المكتشفة تم تعيينها كأدمن. يمكنك إضافة حسابات مُدارة لاحقاً من تبويب الحسابات.',
      notif_title: 'إشعارات شاشة الـ PS4',
      notif_master_label: 'تفعيل إشعارات PS4',
      notif_master_desc: 'إظهار إشعارات فورية على شاشة التلفزيون عند التعديلات والتنبيهات',
      notif_lang_label: 'لغة إشعارات الـ PS4:',
      notif_lang_auto: 'تلقائي (النظام)',
      notif_cats_title: 'فئات الإشعارات',
      notif_cat_time: 'الوقت والمؤقتات',
      notif_cat_time_desc: 'تعيين وقت اللعب، إضافة +15د/+30د، مؤقت اللعبة ومؤقت القفل',
      notif_cat_apps: 'حظر وإتاحة الألعاب',
      notif_cat_apps_desc: 'إشعار باسم اللعبة الحقيقي مع تجميع التعديلات المتعددة لمنع الإزعاج',
      notif_cat_roles: 'أدوار الحسابات',
      notif_cat_roles_desc: 'إشعار عند تعيين حساب كأدمن أو مُدار أو إزالة التقييد',
      notif_cat_pin: 'تغيير رمز PIN الأدمن',
      notif_cat_pin_desc: 'تنبيه أمني عند تغيير كلمة السر (لا يعرض الرمز نفسه أبداً)',
      notif_cat_critical: 'التنبيهات الحرجة',
      notif_cat_critical_desc: 'التحذير قبل الإغلاق بدقيقة، منع لعبة محظورة، وانتهاء البريك',
      notif_test_btn: '🔔 إرسال إشعار تجريبي للـ PS4',
      notif_test_sent: 'تم إرسال الإشعار التجريبي إلى شاشة PS4',
      notif_sys_ar: 'لغة النظام: العربية',
      notif_sys_en: 'لغة النظام: English',
      security_title: 'الأمان والنظام',
      current_pin: 'الرمز الحالي',
      new_pin: 'الرمز الجديد (6+ أرقام)',
      change_pin_btn: 'تغيير رمز PIN',
      shutdown_daemon: 'إيقاف PS4Guard بشكل نظيف',
      recent_activity: 'سجل الأحداث الأخير',
      nav_home: 'الرئيسية',
      nav_apps: 'التطبيقات',
      nav_time: 'الوقت',
      nav_log: 'السجل',
      online: 'متصل',
      offline: 'غير متصل',
      dry_run: 'تجريبي',
      home_screen: 'الشاشة الرئيسية',
      admin_user: 'حساب الأدمن (معفى)',
      no_user: 'لا يوجد مستخدم',
      unlimited: 'غير محدود',
      remaining: 'متبقي',
      blocked: 'محظور',
      allowed: 'مسموح',
      homebrew_tag: 'هومبرو',
      game_tag: 'لعبة',
      phase_idle: 'خامل',
      phase_playing: 'يلعب الآن',
      phase_cooldown: 'في استراحة',
      phase_daily_locked: 'انتهى الحد اليومي',
      phase_manual_lock: 'مقفل يدوياً',
      phase_outside_schedule: 'خارج أوقات السماح',
      phase_kill_switch: 'USB Kill-Switch نشط',
      saved_ok: 'تم الحفظ بنجاح',
      confirm_terminate: 'هل تريد إغلاق التطبيق المفتوح الآن فوراً؟',
      confirm_shutdown: 'هل تريد إيقاف خدمة PS4Guard؟ ستحتاج لإعادة إرسالها عبر elfldr لتشغيلها مجدداً.',
      no_apps: 'لا توجد تطبيقات مطابقة للبحث',
      no_events: 'لا توجد أحداث مسجلة بعد',
      pin_changed_ok: 'تم تغيير الرمز بنجاح. سجّل الدخول بالرمز الجديد.',
      clock_synced: 'تمت مزامنة توقيت الـ PS4 بنجاح',
      terminated_ok: 'تم إغلاق التطبيق المفتوح',
      no_fg_app: 'لا يوجد تطبيق مفتوح حالياً لإغلاقه',
      bonus_ok: 'تمت إضافة الوقت الإضافي',
      lock_on: 'تم قفل الحساب فوراً',
      lock_off: 'تم فتح قفل الحساب',
      toggle_block_label: 'حظر',
      toggle_allow_label: 'سماح',
      invalid_tid: 'صيغة Title ID غير صالحة',
      save_now_btn: 'حفظ الآن',
      pending_apps_saving: 'سيتم حفظ التغييرات معاً خلال ثوانٍ...',
      about_title: 'حول التطبيق',
      about_desc: 'مشروع مفتوح المصدر (GNU GPLv3) للرقابة الأبوية وإدارة وقت اللعب على أجهزة PS4.',
      about_github: 'المستودع على GitHub',
      about_kofi: 'دعم المشروع (Ko-fi)'
    },
    en: {
      login_sub: 'Enter Admin PIN to manage your PS4',
      remember_device: 'Remember session on this device',
      login_btn: 'Sign In',
      must_rotate_pin: 'You must rotate the default PIN (1234) before changing settings.',
      new_pin_label: 'New PIN (at least 6 digits)',
      save_new_pin: 'Save New PIN',
      logout: 'Logout',
      managed_account: 'Managed Account:',
      live_status: 'Live Status',
      current_app: 'Foreground App',
      console_user: 'Active PS4 User',
      daily_usage: 'Daily Playtime',
      session_usage: 'Current Session',
      break_remaining: 'Break Remaining',
      quick_controls: 'Quick Controls',
      refresh: 'Refresh',
      terminate_now: 'Terminate Now',
      lock_account: 'Lock Account',
      unlock_account: 'Unlock Account',
      bonus_15: '+15 min',
      bonus_30: '+30 min',
      filter_mode_title: 'App Filter Mode',
      blacklist_btn: 'Blacklist',
      whitelist_btn: 'Whitelist',
      blacklist_hint: 'Blacklist: all games allowed except apps toggled ON below.',
      whitelist_hint: 'Whitelist: all apps blocked by default except apps toggled ON below (Admin & OS always protected).',
      web_browser_name: 'Internet Browser (PS4)',
      installed_apps: 'Installed Games & Homebrew',
      rescan: 'Rescan',
      search_apps: 'Search by name or Title ID...',
      filter_all: 'All',
      filter_games: 'Games',
      filter_homebrew: 'Homebrew',
      filter_listed: 'In List',
      manual_tid_label: 'Add Title ID manually to active list:',
      add: 'Add',
      time_limits_title: 'Playtime & Break Limits',
      daily_limit_min: 'Daily Limit (minutes)',
      session_limit_min: 'Session Limit (min)',
      cooldown_min: 'Break Duration (min)',
      fulltime_title: 'Full-Time Mode (24/7)',
      fulltime_sub: 'Allow play all day with no daily schedule curfew',
      schedule_title: 'Daily Allowed Hours (Curfew)',
      sched_from: 'Allowed From',
      sched_to: 'Until',
      save_time: 'Save Settings',
      sync_clock: 'Sync PS4 Clock',
      app_timer_title: 'Quick timer for active app:',
      app_timer_for: 'Timer for',
      app_timer_paused: 'Paused until this app is open',
      app_timer_set_ok: 'App timer started',
      app_timer_cancel_ok: 'App timer cancelled',
      lock_timer_title: 'Auto-lock account after:',
      lock_timer_active_label: 'Account auto-locks in',
      lock_timer_set_ok: 'Scheduled lock started',
      lock_timer_cancel_ok: 'Scheduled lock cancelled',
      cancel: 'Cancel',
      set_btn: 'Set',
      mins_short: 'mins',
      used_label: 'Used',
      invalid_minutes: 'Enter valid minutes (1 - 1440)',
      nav_users: 'Users',
      manage_accounts_btn: 'Users',
      no_managed_hint: 'No managed accounts yet. Add one from the Users tab to start monitoring.',
      open_users_tab: 'Manage Accounts',
      users_roles_title: 'PS4 Accounts & Roles',
      users_roles_desc: 'Assign each console account as Admin (always exempt), Managed (monitored), or Unassigned.',
      role_admin: 'Admin',
      role_managed: 'Managed',
      role_unassigned: 'Unassigned',
      keep_one_admin: 'At least one Admin account must remain.',
      active_now: 'Active',
      signed_in: 'Signed In',
      global_block_title: 'Admin-Only Blocked Apps',
      global_block_desc: 'Any Title ID here (e.g., Companion PKG) is automatically blocked on ALL managed accounts while staying open for Admins.',
      global_block_empty: 'No globally blocked apps configured yet.',
      setup_welcome: 'PS4Guard First-Run Setup',
      setup_subtitle: 'Quick 3-step onboarding with zero manual config files',
      setup_step1_title: '1. Choose Admin PIN',
      setup_step1_desc: 'Protects your control panel and prevents unauthorized policy changes.',
      setup_pin_label: 'Admin PIN (4–32 chars)',
      setup_pin_confirm: 'Confirm Admin PIN',
      setup_step2_title: '2. Select Admin Account(s)',
      setup_step2_desc: 'Admin accounts are completely exempt from all time limits and app blocks.',
      setup_step3_title: '3. Select Managed Account(s)',
      setup_step3_desc: 'Choose child/managed accounts to protect (you can change roles anytime later).',
      next_btn: 'Next',
      back_btn: 'Back',
      finish_setup: 'Finish & Launch',
      pin_too_short: 'PIN must be at least 4 characters (and cannot be 1234).',
      pin_mismatch: 'PIN confirmation does not match.',
      select_one_admin: 'Select at least one Admin account to continue.',
      no_ps4_users: 'No PS4 accounts detected yet. Tap Refresh after signing in on your PS4.',
      no_remaining_users: 'All detected accounts are assigned as Admin. You can add managed accounts later.',
      notif_title: 'PS4 Screen Notifications',
      notif_master_label: 'Enable PS4 Notifications',
      notif_master_desc: 'Show instant TV popups for parent updates and playtime alerts',
      notif_lang_label: 'PS4 Notification Language:',
      notif_lang_auto: 'Auto (System)',
      notif_cats_title: 'Notification Categories',
      notif_cat_time: 'Time & Timers',
      notif_cat_time_desc: 'Daily/session limits, +15m/+30m bonus, app & lock timers',
      notif_cat_apps: 'Game & App Access',
      notif_cat_apps_desc: 'Real game names with smart batching to prevent spam',
      notif_cat_roles: 'Account Roles',
      notif_cat_roles_desc: 'Notify when an account becomes Admin, Managed, or Unassigned',
      notif_cat_pin: 'Admin PIN Changed',
      notif_cat_pin_desc: 'Security alert when PIN is updated (never shows the PIN)',
      notif_cat_critical: 'Critical Warnings',
      notif_cat_critical_desc: '1-minute warning, blocked app launch alert, and break finished',
      notif_test_btn: '🔔 Send Test Notification to PS4',
      notif_test_sent: 'Test notification sent to PS4 screen',
      notif_sys_ar: 'System Lang: Arabic',
      notif_sys_en: 'System Lang: English',
      security_title: 'Security & System',
      current_pin: 'Current PIN',
      new_pin: 'New PIN (6+ digits)',
      change_pin_btn: 'Change PIN',
      shutdown_daemon: 'Shut Down PS4Guard Cleanly',
      recent_activity: 'Recent Activity',
      nav_home: 'Home',
      nav_apps: 'Apps',
      nav_time: 'Time',
      nav_log: 'Activity',
      online: 'Online',
      offline: 'Offline',
      dry_run: 'Dry-Run',
      home_screen: 'Home Screen',
      admin_user: 'Admin (Exempt)',
      no_user: 'No Active User',
      unlimited: 'Unlimited',
      remaining: 'left',
      blocked: 'Blocked',
      allowed: 'Allowed',
      homebrew_tag: 'Homebrew',
      game_tag: 'Game',
      phase_idle: 'Idle',
      phase_playing: 'Playing',
      phase_cooldown: 'On Break',
      phase_daily_locked: 'Daily Cap Reached',
      phase_manual_lock: 'Manually Locked',
      phase_outside_schedule: 'Outside Allowed Hours',
      phase_kill_switch: 'USB Kill-Switch Active',
      saved_ok: 'Saved successfully',
      confirm_terminate: 'Close the active application immediately?',
      confirm_shutdown: 'Shut down PS4Guard? You will need elfldr to start it again.',
      no_apps: 'No matching applications found',
      no_events: 'No audit events recorded yet',
      pin_changed_ok: 'PIN updated. Please sign in with the new PIN.',
      clock_synced: 'PS4 clock synced successfully',
      terminated_ok: 'Foreground application closed',
      no_fg_app: 'No active application to close',
      bonus_ok: 'Bonus time granted',
      lock_on: 'Account locked immediately',
      lock_off: 'Account unlocked',
      toggle_block_label: 'Block',
      toggle_allow_label: 'Allow',
      invalid_tid: 'Invalid Title ID format',
      save_now_btn: 'Save Now',
      pending_apps_saving: 'Batching changes — saving in a moment...',
      about_title: 'About PS4Guard',
      about_desc: 'Open-source (GNU GPLv3) parental control, playtime manager, and app filter for PS4.',
      about_github: 'GitHub Repository',
      about_kofi: 'Support on Ko-fi'
    }
  };

  const state = {
    lang: localStorage.getItem(LANG_KEY) || 'ar',
    token: localStorage.getItem(TOKEN_KEY) || sessionStorage.getItem(TOKEN_KEY) || '',
    loginPinTemp: '',
    status: null,
    policy: null,
    systemUsers: {},
    allUsersList: [],
    installedApps: [],
    auditEvents: [],
    selectedUid: '',
    activeTab: 'dashboard',
    appFilter: 'all',
    appSearch: '',
    pendingAppSaveTimer: null,
    pendingAppChangeCount: 0,
    pollTimer: null,
    // First-run onboarding wizard state
    setupRequired: false,
    setupPinConfigured: false,
    setupStep: 1,
    setupUsers: [],
    setupAdminIds: new Set(),
    setupManagedIds: new Set()
  };

  const $ = (id) => document.getElementById(id);

  function t(key) {
    return (I18N[state.lang] && I18N[state.lang][key]) || I18N.en[key] || key;
  }

  function showToast(msg, kind = 'ok') {
    const el = $('toast');
    el.textContent = msg;
    el.className = `toast ${kind}`;
    clearTimeout(showToast._t);
    showToast._t = setTimeout(() => el.classList.add('hidden'), 2600);
  }

  function applyLanguage() {
    const isAr = state.lang === 'ar';
    document.documentElement.lang = state.lang;
    document.documentElement.dir = isAr ? 'rtl' : 'ltr';
    $('lang-btn').textContent = isAr ? 'EN' : 'عربي';
    $('auth-lang-btn').textContent = isAr ? 'English' : 'العربية';
    $('setup-lang-btn').textContent = isAr ? 'English' : 'العربية';

    document.querySelectorAll('[data-i18n]').forEach((el) => {
      el.textContent = t(el.dataset.i18n);
    });
    document.querySelectorAll('[data-i18n-placeholder]').forEach((el) => {
      el.placeholder = t(el.dataset.i18nPlaceholder);
    });
    if (state.setupRequired) {
      renderSetupWizard();
    }
    renderAll();
  }

  function saveToken(token, remember) {
    state.token = token;
    localStorage.removeItem(TOKEN_KEY);
    sessionStorage.removeItem(TOKEN_KEY);
    if (token) {
      (remember ? localStorage : sessionStorage).setItem(TOKEN_KEY, token);
    }
  }

  async function api(method, path, body = null) {
    const headers = {};
    if (state.token) {
      headers['Authorization'] = `Bearer ${state.token}`;
    }
    if (body !== null) {
      headers['Content-Type'] = 'application/json';
    }
    const resp = await fetch(path, {
      method,
      headers,
      body: body !== null ? JSON.stringify(body) : undefined
    });

    let data = {};
    try {
      data = await resp.json();
    } catch (_) {
      data = {};
    }

    if (resp.status === 401 && path !== '/api/v1/auth/login') {
      handleUnauthorized();
      throw new Error(data.message || 'Unauthorized');
    }
    if (!resp.ok) {
      const err = new Error(data.message || `HTTP ${resp.status}`);
      err.code = data.error || '';
      err.status = resp.status;
      throw err;
    }
    return data;
  }

  function handleUnauthorized() {
    stopPolling();
    saveToken('', false);
    $('app-shell').classList.add('hidden');
    $('auth-screen').classList.remove('hidden');
    $('rotate-pin-form').classList.add('hidden');
    $('login-form').classList.remove('hidden');
    $('pin-input').value = '';
  }

  function setConnState(online) {
    const pill = $('conn-pill');
    pill.classList.remove('online', 'offline');
    pill.classList.add(online ? 'online' : 'offline');
    if (!online) {
      $('conn-text').textContent = t('offline');
    } else if (state.status && state.status.dry_run_mode) {
      $('conn-text').textContent = `${t('online')} • ${t('dry_run')}`;
    } else {
      $('conn-text').textContent = t('online');
    }
  }

  function fmtHoursMin(sec) {
    const s = Math.max(0, Math.floor(sec || 0));
    const isAr = state.lang === 'ar';
    if (s <= 0) return isAr ? '0 د' : '0m';
    if (s < 60) return isAr ? '< 1 د' : '< 1m';
    const totalMin = Math.floor(s / 60);
    const h = Math.floor(totalMin / 60);
    const m = totalMin % 60;
    if (isAr) {
      if (h > 0 && m > 0) return `${h} س ${m} د`;
      if (h > 0) return `${h} س`;
      return `${m} د`;
    }
    if (h > 0 && m > 0) return `${h}h ${m}m`;
    if (h > 0) return `${h}h`;
    return `${m}m`;
  }

  function minToHHMM(mins) {
    const clamped = Math.max(0, Math.min(1439, Math.floor(mins || 0)));
    const h = String(Math.floor(clamped / 60)).padStart(2, '0');
    const m = String(clamped % 60).padStart(2, '0');
    return `${h}:${m}`;
  }

  function hhmmToMin(str) {
    const parts = (str || '').split(':');
    if (parts.length !== 2) return 0;
    const h = parseInt(parts[0], 10);
    const m = parseInt(parts[1], 10);
    if (Number.isNaN(h) || Number.isNaN(m)) return 0;
    return Math.max(0, Math.min(1439, h * 60 + m));
  }

  function resolveUserName(uid) {
    const key = String(uid);
    const stUser = state.status && state.status.users && state.status.users[key];
    if (stUser && stUser.ps4_username) return stUser.ps4_username;
    if (state.systemUsers && state.systemUsers[key]) return state.systemUsers[key];
    if (state.status && String(state.status.active_user_id) === key && state.status.active_user_name) {
      return state.status.active_user_name;
    }
    if (stUser && stUser.display_name) return stUser.display_name;
    const polUser = state.policy && state.policy.user_policies && state.policy.user_policies[key];
    if (polUser && polUser.display_name) return polUser.display_name;
    return key;
  }

  function getSelectedPolicy() {
    if (!state.policy || !state.policy.user_policies || !state.selectedUid) return null;
    return state.policy.user_policies[state.selectedUid] || null;
  }

  function getSelectedUserState() {
    if (!state.status || !state.status.users || !state.selectedUid) return null;
    return state.status.users[state.selectedUid] || null;
  }

  function switchTab(tab) {
    state.activeTab = tab;
    document.querySelectorAll('.nav-btn').forEach((b) => b.classList.toggle('active', b.dataset.tab === tab));
    $('notif-nav-btn').classList.toggle('active', tab === 'notifications');
    document.querySelectorAll('.tab-panel').forEach((p) => p.classList.add('hidden'));
    const panel = $(`tab-${tab}`);
    if (panel) panel.classList.remove('hidden');
    if (tab === 'activity') {
      api('GET', '/api/v1/audit?limit=50').then((r) => {
        state.auditEvents = r.events || [];
        renderAuditTab();
      }).catch(() => {});
    } else if (tab === 'time') {
      renderTimeTab();
    } else if (tab === 'users') {
      refreshSystemUsers();
    } else if (tab === 'notifications') {
      renderNotificationsTab();
    } else if (tab === 'dashboard') {
      renderDashboard();
    }
  }

  function ensureSelectedUid() {
    const uids = Object.keys((state.policy && state.policy.user_policies) || {});
    if (uids.length === 0) {
      state.selectedUid = '';
    } else if (!uids.includes(state.selectedUid)) {
      state.selectedUid = uids[0];
    }

    const pills = $('account-pills');
    pills.innerHTML = '';
    $('no-managed-banner').classList.toggle(
      'hidden',
      uids.length > 0 || state.activeTab === 'users' || state.activeTab === 'notifications'
    );

    uids.forEach((uid) => {
      const btn = document.createElement('button');
      btn.type = 'button';
      btn.className = `account-pill${uid === state.selectedUid ? ' active' : ''}`;

      const uSt = state.status && state.status.users && state.status.users[uid];
      const dot = document.createElement('span');
      dot.className = 'status-dot';
      if (uSt) {
        if (uSt.manual_lock_active || uSt.phase === 'daily_locked') dot.classList.add('locked');
        else if (uSt.phase === 'cooldown' || uSt.outside_schedule) dot.classList.add('warn');
        else if (uSt.phase === 'playing') dot.classList.add('playing');
      }

      const lbl = document.createElement('span');
      lbl.textContent = resolveUserName(uid);

      btn.append(dot, lbl);
      btn.addEventListener('click', () => {
        state.selectedUid = uid;
        renderAll();
        renderTimeTab();
      });
      pills.appendChild(btn);
    });
  }

  function renderTimersSnapshot() {
    if (!state.status) return;
    const st = state.status;
    const fg = st.foreground_app || {};
    const uState = getSelectedUserState();
    if (!uState) return;

    const fgRunning = !fg.is_system_shell && !!fg.title_id && fg.app_id > 0;
    const isPlayingNow =
      !st.kill_switch_active &&
      String(st.active_user_id) === String(state.selectedUid) &&
      uState.phase === 'playing' &&
      !uState.manual_lock_active &&
      !uState.outside_schedule &&
      fgRunning;

    // 1. Daily Playtime (clean hours & minutes only)
    const dLim = uState.effective_daily_limit_sec || 0;
    const dUsed = uState.daily_total_used_sec || 0;
    const dBar = $('daily-bar');
    if (dLim > 0) {
      const dRem = Math.max(0, dLim - dUsed);
      $('daily-val').textContent = fmtHoursMin(dRem);
      $('daily-rem').textContent = `${t('used_label')}: ${fmtHoursMin(dUsed)} / ${fmtHoursMin(dLim)}`;
      const dPct = Math.min(100, (dUsed / dLim) * 100);
      dBar.style.width = `${dPct}%`;
      dBar.className = `progress-fill${dPct >= 95 ? ' danger' : dPct >= 75 ? ' warn' : ''}`;
    } else {
      $('daily-val').textContent = fmtHoursMin(dUsed);
      $('daily-rem').textContent = t('unlimited');
      dBar.style.width = '0%';
      dBar.className = 'progress-fill';
    }

    // 2. Session or Break (clean hours & minutes only)
    const sBar = $('session-bar');
    if (uState.phase === 'cooldown') {
      $('session-box-label').textContent = t('break_remaining');
      $('session-val').textContent = fmtHoursMin(uState.cooldown_remaining_sec || 0);
      $('session-rem').textContent = t('phase_cooldown');
      sBar.style.width = '100%';
      sBar.className = 'progress-fill warn';
    } else {
      $('session-box-label').textContent = t('session_usage');
      const sLim = uState.effective_session_limit_sec || 0;
      const sUsed = uState.current_session_used_sec || 0;
      if (sLim > 0) {
        const sRem = Math.max(0, sLim - sUsed);
        $('session-val').textContent = fmtHoursMin(sRem);
        $('session-rem').textContent = `${t('used_label')}: ${fmtHoursMin(sUsed)} / ${fmtHoursMin(sLim)}`;
        const sPct = Math.min(100, (sUsed / sLim) * 100);
        sBar.style.width = `${sPct}%`;
        sBar.className = `progress-fill${sPct >= 95 ? ' danger' : sPct >= 75 ? ' warn' : ''}`;
      } else {
        $('session-val').textContent = fmtHoursMin(sUsed);
        $('session-rem').textContent = t('unlimited');
        sBar.style.width = '0%';
        sBar.className = 'progress-fill';
      }
    }

    // 3. Current App Timer
    const appRem = uState.app_timer_remaining_sec || 0;
    const appDur = uState.app_timer_duration_sec || appRem;
    if (appRem > 0 && uState.app_timer_title_id) {
      const matchesTarget = isPlayingNow && fg.title_id === uState.app_timer_title_id;
      $('app-timer-countdown').textContent = fmtHoursMin(appRem);
      $('app-timer-sub').textContent = matchesTarget ? uState.app_timer_title_id : t('app_timer_paused');
      const pct = appDur > 0 ? Math.min(100, ((appDur - appRem) / appDur) * 100) : 0;
      const bar = $('app-timer-bar');
      bar.style.width = `${pct}%`;
      bar.className = `progress-fill${appRem <= 60 ? ' danger' : pct >= 75 ? ' warn' : ''}`;
    }

    // 4. Scheduled Account Lock Timer
    const lockRem = uState.scheduled_lock_remaining_sec || 0;
    const lockDur = uState.scheduled_lock_duration_sec || lockRem;
    if (lockRem > 0 && !uState.manual_lock_active) {
      $('lock-timer-countdown').textContent = fmtHoursMin(lockRem);
      const pct = lockDur > 0 ? Math.min(100, ((lockDur - lockRem) / lockDur) * 100) : 0;
      $('lock-timer-bar').style.width = `${pct}%`;
    }
  }

  function renderDashboard() {
    if (!state.status) return;
    const st = state.status;
    const fg = st.foreground_app || {};
    const uState = getSelectedUserState();
    const fgRunning = !fg.is_system_shell && !!fg.title_id && fg.app_id > 0;

    // Foreground app
    if (!fgRunning) {
      $('fg-app-name').textContent = t('home_screen');
      $('fg-app-id').textContent = fg.title_id || 'NPXS20001';
      $('terminate-btn').disabled = true;
    } else {
      $('fg-app-name').textContent = fg.title || fg.title_id;
      $('fg-app-id').textContent = `${fg.title_id} • #${fg.app_id}`;
      $('terminate-btn').disabled = false;
    }

    // Active console user (real PS4 profile username)
    if (st.active_user_id === -1) {
      $('console-user-label').textContent = t('no_user');
    } else {
      const realName = resolveUserName(st.active_user_id);
      if (st.is_active_user_admin) {
        $('console-user-label').textContent = realName && realName !== String(st.active_user_id)
          ? `${realName} • ${t('admin_user')}`
          : `${t('admin_user')} (${st.active_user_id})`;
      } else {
        $('console-user-label').textContent = realName && realName !== String(st.active_user_id)
          ? `${realName} (${st.active_user_id})`
          : String(st.active_user_id);
      }
    }

    // Phase badge
    const badge = $('phase-badge');
    badge.className = 'badge';
    if (st.kill_switch_active) {
      badge.textContent = t('phase_kill_switch');
      badge.classList.add('warning');
    } else if (!uState) {
      badge.textContent = '—';
    } else if (uState.manual_lock_active) {
      badge.textContent = t('phase_manual_lock');
      badge.classList.add('danger');
    } else if (uState.outside_schedule) {
      badge.textContent = t('phase_outside_schedule');
      badge.classList.add('warning');
    } else if (uState.phase === 'cooldown') {
      badge.textContent = t('phase_cooldown');
      badge.classList.add('warning');
    } else if (uState.phase === 'daily_locked') {
      badge.textContent = t('phase_daily_locked');
      badge.classList.add('danger');
    } else if (uState.phase === 'playing') {
      badge.textContent = t('phase_playing');
      badge.classList.add('success');
    } else {
      badge.textContent = t('phase_idle');
    }

    if (!uState) return;

    // App Timer panel visibility
    const hasAppTimer = (uState.app_timer_remaining_sec || 0) > 0 && !!uState.app_timer_title_id;
    const showAppPanel = fgRunning || hasAppTimer;
    $('app-timer-panel').classList.toggle('hidden', !showAppPanel);
    $('app-timer-active').classList.toggle('hidden', !hasAppTimer);
    $('app-timer-picker').classList.toggle('hidden', !fgRunning);
    if (hasAppTimer) {
      const appTitle = uState.app_timer_title || uState.app_timer_title_id;
      $('app-timer-label').textContent = `${t('app_timer_for')} ${appTitle}`;
    }

    // Conditional +15m / +30m bonus buttons (shown only when a time limit/timer is active)
    const dLim = uState.effective_daily_limit_sec || 0;
    const sLim = uState.effective_session_limit_sec || 0;
    const hasActiveBudget = dLim > 0 || sLim > 0 || uState.phase === 'cooldown' || hasAppTimer;
    $('bonus-15-btn').classList.toggle('hidden', !hasActiveBudget);
    $('bonus-30-btn').classList.toggle('hidden', !hasActiveBudget);

    // Lock toggle button & Scheduled Lock Timer section
    const lockBtn = $('lock-toggle-btn');
    const isLocked = !!uState.manual_lock_active;
    if (isLocked) {
      lockBtn.textContent = t('unlock_account');
      lockBtn.className = 'btn success';
    } else {
      lockBtn.textContent = t('lock_account');
      lockBtn.className = 'btn danger';
    }

    const hasLockTimer = !isLocked && (uState.scheduled_lock_remaining_sec || 0) > 0;
    $('lock-timer-section').classList.toggle('hidden', isLocked);
    $('lock-timer-active').classList.toggle('hidden', !hasLockTimer);

    // Render calm H/M time snapshot
    renderTimersSnapshot();
  }

  function renderAppsTab() {
    const up = getSelectedPolicy();
    if (!up) return;

    const mode = up.app_filter_mode || (up.default_action === 'block' ? 'whitelist' : 'blacklist');
    const isWL = mode === 'whitelist';
    const blockedSet = new Set(up.blocked_apps || []);
    const allowedSet = new Set(up.allowed_apps || []);
    const activeSet = isWL ? allowedSet : blockedSet;

    $('mode-badge').textContent = isWL ? 'Whitelist' : 'Blacklist';
    $('mode-blacklist-btn').classList.toggle('active', !isWL);
    $('mode-whitelist-btn').classList.toggle('active', isWL);
    $('mode-hint').textContent = isWL ? t('whitelist_hint') : t('blacklist_hint');

    // Dedicated Web Browser toggle: checked = BLOCKED (red switch)
    const browserBlocked = isWL ? !allowedSet.has(BROWSER_TID) : blockedSet.has(BROWSER_TID);
    $('browser-block-toggle').checked = browserBlocked;
    const bBadge = $('browser-status-badge');
    bBadge.textContent = browserBlocked ? t('blocked') : t('allowed');
    bBadge.className = `badge ${browserBlocked ? 'danger' : 'success'}`;

    // Merge installed apps with any custom IDs present in the active list
    const mergedMap = new Map();
    state.installedApps.forEach((a) => mergedMap.set(a.title_id, a));
    activeSet.forEach((tid) => {
      if (tid !== BROWSER_TID && !mergedMap.has(tid)) {
        mergedMap.set(tid, {
          title_id: tid,
          title: tid,
          category: '',
          is_homebrew: !tid.startsWith('CUSA') && !tid.startsWith('PPSA')
        });
      }
    });

    const q = state.appSearch.trim().toLowerCase();
    let list = Array.from(mergedMap.values()).filter((a) => a.title_id !== BROWSER_TID);
    if (state.appFilter === 'games') list = list.filter((a) => !a.is_homebrew);
    if (state.appFilter === 'homebrew') list = list.filter((a) => a.is_homebrew);
    if (state.appFilter === 'listed') list = list.filter((a) => activeSet.has(a.title_id));
    if (q) {
      list = list.filter((a) =>
        a.title.toLowerCase().includes(q) || a.title_id.toLowerCase().includes(q)
      );
    }

    const container = $('apps-list');
    container.innerHTML = '';
    if (list.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'muted';
      empty.style.padding = '12px 0';
      empty.textContent = t('no_apps');
      container.appendChild(empty);
      return;
    }

    list.forEach((app) => {
      const inList = activeSet.has(app.title_id);
      const isAppBlocked = isWL ? !inList : inList;

      const row = document.createElement('div');
      row.className = 'app-item';

      const info = document.createElement('div');
      info.className = 'app-info';

      const nameEl = document.createElement('div');
      nameEl.className = 'app-name';
      nameEl.textContent = app.title;

      const meta = document.createElement('div');
      meta.className = 'app-meta';

      const tidSpan = document.createElement('span');
      tidSpan.className = 'mono';
      tidSpan.textContent = app.title_id;

      const typeBadge = document.createElement('span');
      typeBadge.className = `badge ${app.is_homebrew ? 'warning' : 'primary'}`;
      typeBadge.textContent = app.is_homebrew ? t('homebrew_tag') : t('game_tag');

      const stBadge = document.createElement('span');
      stBadge.className = `badge ${isAppBlocked ? 'danger' : 'success'}`;
      stBadge.textContent = isAppBlocked ? t('blocked') : t('allowed');

      meta.append(tidSpan, typeBadge, stBadge);
      info.append(nameEl, meta);

      const swLabel = document.createElement('label');
      swLabel.className = isWL ? 'switch' : 'switch danger-toggle';
      swLabel.title = isWL ? t('toggle_allow_label') : t('toggle_block_label');

      const chk = document.createElement('input');
      chk.type = 'checkbox';
      chk.checked = inList;
      chk.addEventListener('change', () => toggleAppInActiveList(app.title_id, chk.checked));

      const slider = document.createElement('span');
      slider.className = 'slider';
      swLabel.append(chk, slider);

      row.append(info, swLabel);
      container.appendChild(row);
    });
  }

  function syncTimeFormControls() {
    const dailyUnlim = $('daily-unlimited').checked;
    const dailyInput = $('daily-limit-min');
    dailyInput.disabled = dailyUnlim;
    if (dailyUnlim) {
      dailyInput.value = '0';
    } else if (parseInt(dailyInput.value || '0', 10) <= 0) {
      dailyInput.value = '120';
    }

    const sessUnlim = $('session-unlimited').checked;
    const sessInput = $('session-limit-min');
    sessInput.disabled = sessUnlim;
    if (sessUnlim) {
      sessInput.value = '0';
    } else if (parseInt(sessInput.value || '0', 10) <= 0) {
      sessInput.value = '60';
    }

    const isFullTime = $('fulltime-toggle').checked;
    $('schedule-window-box').classList.toggle('disabled', isFullTime);
    $('sched-start').disabled = isFullTime;
    $('sched-end').disabled = isFullTime;
  }

  function renderTimeTab() {
    const up = getSelectedPolicy();
    if (!up) return;
    const dMin = Math.round((up.daily_total_limit_sec || 0) / 60);
    const sMin = Math.round((up.session_limit_sec || 0) / 60);
    const cMin = Math.round((up.cooldown_duration_sec || 0) / 60);

    $('daily-limit-min').value = String(dMin);
    $('daily-unlimited').checked = dMin === 0;
    $('session-limit-min').value = String(sMin);
    $('session-unlimited').checked = sMin === 0;
    $('cooldown-min').value = String(cMin);

    const startMin = up.allowed_start_min || 0;
    const endMin = (typeof up.allowed_end_min === 'number') ? up.allowed_end_min : 1440;
    const isEffectivelyFullTime =
      !up.schedule_enabled ||
      startMin === endMin ||
      (startMin === 0 && (endMin === 1439 || endMin === 1440));
    $('fulltime-toggle').checked = isEffectivelyFullTime;
    $('sched-start').value = minToHHMM(startMin);
    $('sched-end').value = minToHHMM(endMin === 1440 ? 0 : endMin);
    syncTimeFormControls();

    const localTzMin = -new Date().getTimezoneOffset();
    const tzHrs = localTzMin / 60;
    const sign = tzHrs >= 0 ? '+' : '';
    $('tz-hint').textContent = `Local TZ: UTC${sign}${tzHrs}`;
  }

  function renderAuditTab() {
    const container = $('audit-list');
    container.innerHTML = '';
    const events = (state.auditEvents || []).slice().reverse();
    if (events.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'muted';
      empty.textContent = t('no_events');
      container.appendChild(empty);
      return;
    }

    events.forEach((ev) => {
      const item = document.createElement('div');
      item.className = 'audit-item';

      const top = document.createElement('div');
      top.className = 'audit-top';

      const badge = document.createElement('span');
      badge.className = 'badge';
      if (ev.type === 'app_terminated' || ev.type === 'auth_lockout_triggered' || ev.type === 'clock_tamper_detected') {
        badge.classList.add('danger');
      } else if (ev.type === 'cooldown_entered' || ev.type === 'warning_issued' || ev.type === 'kill_switch_engaged') {
        badge.classList.add('warning');
      } else if (ev.type === 'session_started' || ev.type === 'cooldown_cleared') {
        badge.classList.add('success');
      } else {
        badge.classList.add('primary');
      }
      badge.textContent = ev.title ? `${ev.type} • ${ev.title}` : ev.type;

      const ts = document.createElement('span');
      ts.className = 'mono';
      ts.textContent = ev.ts ? new Date(ev.ts * 1000).toLocaleTimeString() : '';

      top.append(badge, ts);

      const det = document.createElement('div');
      det.className = 'audit-detail';
      det.textContent = ev.detail || '';

      item.append(top, det);
      container.appendChild(item);
    });
  }

  function renderUsersTab() {
    if (!state.policy) return;
    const container = $('users-roles-list');
    container.innerHTML = '';

    const admins = new Set((state.policy.admin_user_ids || []).map(Number));
    const managedMap = state.policy.user_policies || {};
    const users = state.allUsersList || [];

    if (users.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'muted';
      empty.textContent = t('no_ps4_users');
      container.appendChild(empty);
    } else {
      users.forEach((u) => {
        const uid = Number(u.user_id);
        const role = admins.has(uid)
          ? 'admin'
          : (Object.prototype.hasOwnProperty.call(managedMap, String(uid)) ? 'managed' : 'unassigned');

        const row = document.createElement('div');
        row.className = 'role-row';

        const top = document.createElement('div');
        top.className = 'role-top';

        const left = document.createElement('div');
        const nameEl = document.createElement('div');
        nameEl.className = 'app-name';
        nameEl.textContent = u.username || String(uid);
        const meta = document.createElement('div');
        meta.className = 'app-meta';
        const idSpan = document.createElement('span');
        idSpan.className = 'mono';
        idSpan.textContent = String(uid);
        meta.appendChild(idSpan);
        if (u.is_active) {
          const b = document.createElement('span');
          b.className = 'badge success';
          b.textContent = t('active_now');
          meta.appendChild(b);
        } else if (u.logged_in) {
          const b = document.createElement('span');
          b.className = 'badge primary';
          b.textContent = t('signed_in');
          meta.appendChild(b);
        }
        left.append(nameEl, meta);
        top.appendChild(left);

        const seg = document.createElement('div');
        seg.className = 'role-seg';
        [
          ['admin', t('role_admin'), 'active-admin'],
          ['managed', t('role_managed'), 'active-managed'],
          ['unassigned', t('role_unassigned'), 'active-unassigned']
        ].forEach(([rKey, label, activeCls]) => {
          const b = document.createElement('button');
          b.type = 'button';
          b.className = `role-btn${role === rKey ? ' ' + activeCls : ''}`;
          b.textContent = label;
          b.addEventListener('click', () => assignUserRole(uid, u.username || '', rKey));
          seg.appendChild(b);
        });

        row.append(top, seg);
        container.appendChild(row);
      });
    }

    // Global Admin-Only Blocked Apps list
    const gbWrap = $('global-blocked-list');
    gbWrap.innerHTML = '';
    const gList = state.policy.global_blocked_apps || [];
    if (gList.length === 0) {
      const empty = document.createElement('span');
      empty.className = 'muted';
      empty.textContent = t('global_block_empty');
      gbWrap.appendChild(empty);
    } else {
      gList.forEach((tid) => {
        const chip = document.createElement('span');
        chip.className = 'tag-chip mono';
        const txt = document.createElement('span');
        txt.textContent = tid;
        const rm = document.createElement('button');
        rm.type = 'button';
        rm.textContent = '×';
        rm.addEventListener('click', () => updateGlobalBlockedApp(tid, false));
        chip.append(txt, rm);
        gbWrap.appendChild(chip);
      });
    }
  }

  async function saveFullPolicyMutation(mutator) {
    if (!state.policy) return;
    const nextPolicy = JSON.parse(JSON.stringify(state.policy));
    const ok = mutator(nextPolicy);
    if (ok === false) return;
    try {
      const saved = await api('PUT', '/api/v1/policy', nextPolicy);
      state.policy = saved;
      await refreshSystemUsers();
      renderAll();
      renderTimeTab();
      showToast(t('saved_ok'), 'ok');
      await refreshStatusOnly();
    } catch (err) {
      showToast(err.message, 'err');
      renderAll();
    }
  }

  async function assignUserRole(uid, username, nextRole) {
    await saveFullPolicyMutation((pol) => {
      const admins = new Set((pol.admin_user_ids || []).map(Number));
      const key = String(uid);
      if (admins.has(uid) && nextRole !== 'admin' && admins.size <= 1) {
        showToast(t('keep_one_admin'), 'err');
        return false;
      }

      if (nextRole === 'admin') {
        admins.add(uid);
        delete pol.user_policies[key];
      } else if (nextRole === 'managed') {
        admins.delete(uid);
        if (!pol.user_policies[key]) {
          pol.user_policies[key] = {
            display_name: username || key,
            app_filter_mode: 'blacklist',
            blocked_apps: [BROWSER_TID],
            allowed_apps: [],
            default_action: 'allow',
            daily_total_limit_sec: 7200,
            session_limit_sec: 3600,
            cooldown_duration_sec: 1800,
            schedule_enabled: false,
            allowed_start_min: 0,
            allowed_end_min: 1440,
            tz_offset_min: -new Date().getTimezoneOffset(),
            warning_thresholds_sec: [300, 60],
            app_rules: {}
          };
        }
      } else {
        admins.delete(uid);
        delete pol.user_policies[key];
      }
      pol.admin_user_ids = Array.from(admins);
      return true;
    });
  }

  async function updateGlobalBlockedApp(tid, add) {
    await saveFullPolicyMutation((pol) => {
      const set = new Set(pol.global_blocked_apps || []);
      if (add) set.add(tid);
      else set.delete(tid);
      pol.global_blocked_apps = Array.from(set).sort();
      return true;
    });
  }

  async function refreshSystemUsers() {
    try {
      const resp = await api('GET', '/api/v1/system/users');
      state.allUsersList = resp.users || [];
      const userMap = {};
      state.allUsersList.forEach((u) => {
        if (u && u.username) userMap[String(u.user_id)] = u.username;
      });
      state.systemUsers = userMap;
      ensureSelectedUid();
      renderUsersTab();
    } catch (_) {}
  }

  function getNotificationSettings() {
    const n = (state.policy && state.policy.notifications) || {};
    return {
      enabled: n.enabled !== false,
      language: n.language || 'auto',
      time_updates: n.time_updates !== false,
      app_access: n.app_access !== false,
      account_roles: n.account_roles !== false,
      security_pin: n.security_pin !== false,
      critical_warnings: n.critical_warnings !== false
    };
  }

  function renderNotificationsTab() {
    if (!state.policy) return;
    const n = getNotificationSettings();
    $('notif-enabled').checked = n.enabled;
    $('notif-time-updates').checked = n.time_updates;
    $('notif-app-access').checked = n.app_access;
    $('notif-account-roles').checked = n.account_roles;
    $('notif-security-pin').checked = n.security_pin;
    $('notif-critical-warnings').checked = n.critical_warnings;
    $('notif-categories-card').classList.toggle('disabled', !n.enabled);

    $('notif-lang-auto').classList.toggle('active', n.language === 'auto');
    $('notif-lang-ar').classList.toggle('active', n.language === 'ar');
    $('notif-lang-en').classList.toggle('active', n.language === 'en');

    const sysLang = (state.status && state.status.system_language) || 'en';
    $('notif-sys-lang-badge').textContent = sysLang === 'ar' ? t('notif_sys_ar') : t('notif_sys_en');
  }

  async function updateNotificationSettings(patch) {
    await saveFullPolicyMutation((pol) => {
      const cur = Object.assign(getNotificationSettings(), pol.notifications || {});
      pol.notifications = Object.assign(cur, patch);
      return true;
    });
  }

  function renderAll() {
    if (!state.token) return;
    ensureSelectedUid();
    renderDashboard();
    renderAppsTab();
    renderUsersTab();
    renderNotificationsTab();
    renderAuditTab();
  }

  async function savePolicyMutation(mutator) {
    if (!state.policy || !state.selectedUid) return;
    const nextPolicy = JSON.parse(JSON.stringify(state.policy));
    const up = nextPolicy.user_policies[state.selectedUid];
    if (!up) return;

    // Strip legacy block/allow entries from app_rules so blocked_apps/allowed_apps are authoritative
    const cleanRules = {};
    Object.entries(up.app_rules || {}).forEach(([k, v]) => {
      if (v && v.action === 'limited') cleanRules[k] = v;
    });
    up.app_rules = cleanRules;

    mutator(up, nextPolicy);

    try {
      const saved = await api('PUT', '/api/v1/policy', nextPolicy);
      state.policy = saved;
      renderAll();
      showToast(t('saved_ok'), 'ok');
      await refreshStatusOnly();
    } catch (err) {
      showToast(err.message, 'err');
      renderAll();
    }
  }

  function updatePendingAppsBar() {
    const bar = $('apps-pending-bar');
    if (!bar) return;
    if (state.pendingAppChangeCount > 0) {
      bar.classList.remove('hidden');
      $('apps-pending-text').textContent =
        `${t('pending_apps_saving')} (${state.pendingAppChangeCount})`;
    } else {
      bar.classList.add('hidden');
    }
  }

  async function flushPendingAppChanges() {
    if (state.pendingAppSaveTimer) {
      clearTimeout(state.pendingAppSaveTimer);
      state.pendingAppSaveTimer = null;
    }
    if (state.pendingAppChangeCount <= 0 || !state.policy) {
      updatePendingAppsBar();
      return;
    }
    state.pendingAppChangeCount = 0;
    updatePendingAppsBar();
    await savePolicyMutation(() => {});
  }

  function queueAppPolicyChange(mutator) {
    if (!state.policy || !state.selectedUid) return;
    const up = state.policy.user_policies[state.selectedUid];
    if (!up) return;
    mutator(up);
    state.pendingAppChangeCount += 1;
    renderAppsTab();
    updatePendingAppsBar();

    if (state.pendingAppSaveTimer) {
      clearTimeout(state.pendingAppSaveTimer);
    }
    state.pendingAppSaveTimer = setTimeout(() => {
      flushPendingAppChanges();
    }, 3000);
  }

  function toggleAppInActiveList(titleId, enabled) {
    queueAppPolicyChange((up) => {
      const isWL = up.app_filter_mode === 'whitelist';
      const key = isWL ? 'allowed_apps' : 'blocked_apps';
      const set = new Set(up[key] || []);
      if (enabled) set.add(titleId);
      else set.delete(titleId);
      up[key] = Array.from(set).sort();
    });
  }

  async function refreshStatusOnly() {
    try {
      state.status = await api('GET', '/api/v1/status');
      setConnState(true);
      ensureSelectedUid();
      renderDashboard();
    } catch (_) {
      setConnState(false);
    }
  }

  async function loadAllData(forceRefreshApps = false) {
    try {
      const [status, policy, appsResp, auditResp, sysUsersResp] = await Promise.all([
        api('GET', '/api/v1/status'),
        api('GET', '/api/v1/policy'),
        api('GET', `/api/v1/system/apps${forceRefreshApps ? '?refresh=1' : ''}`),
        api('GET', '/api/v1/audit?limit=50'),
        api('GET', '/api/v1/system/users').catch(() => ({ users: [] }))
      ]);
      state.status = status;
      state.policy = policy;
      state.installedApps = appsResp.apps || [];
      state.auditEvents = auditResp.events || [];
      state.allUsersList = sysUsersResp.users || [];
      const userMap = {};
      state.allUsersList.forEach((u) => {
        if (u && u.username) userMap[String(u.user_id)] = u.username;
      });
      state.systemUsers = userMap;
      setConnState(true);
      ensureSelectedUid();
      renderAll();
      renderTimeTab();
    } catch (err) {
      setConnState(false);
      if (err.message !== 'Unauthorized') {
        showToast(err.message, 'err');
      }
    }
  }

  function startPolling() {
    stopPolling();
    // Calm 10-second polling (hours & minutes display; zero 1-second visual jitter).
    state.pollTimer = setInterval(() => {
      if (document.visibilityState === 'visible' && state.token) {
        refreshStatusOnly();
      }
    }, 10000);
  }

  function stopPolling() {
    if (state.pollTimer) {
      clearInterval(state.pollTimer);
      state.pollTimer = null;
    }
  }

  // ---------- First-Run Onboarding Wizard ----------
  function showSetupErr(msg) {
    const el = $('setup-err');
    if (!msg) {
      el.classList.add('hidden');
      return;
    }
    el.textContent = msg;
    el.classList.remove('hidden');
  }

  async function fetchSetupUsers() {
    try {
      const r = await api('GET', '/api/v1/setup/users');
      state.setupUsers = r.users || [];
      if (state.setupAdminIds.size === 0 && state.setupUsers.length > 0) {
        const activeU = state.setupUsers.find((u) => u.is_active) || state.setupUsers[0];
        state.setupAdminIds.add(Number(activeU.user_id));
      }
    } catch (_) {
      state.setupUsers = [];
    }
    renderSetupWizard();
  }

  function renderSetupWizard() {
    const step = state.setupStep;
    [1, 2, 3].forEach((n) => {
      $(`setup-step-${n}`).classList.toggle('hidden', step !== n);
      const dot = $(`wiz-dot-${n}`);
      dot.classList.toggle('active', step === n);
      dot.classList.toggle('done', step > n);
    });

    // Step 2: Admin account picker
    const adminList = $('setup-admin-list');
    adminList.innerHTML = '';
    if (state.setupUsers.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'muted';
      empty.textContent = t('no_ps4_users');
      adminList.appendChild(empty);
    } else {
      state.setupUsers.forEach((u) => {
        const uid = Number(u.user_id);
        const row = document.createElement('label');
        row.className = 'app-item';
        row.style.cursor = 'pointer';
        const info = document.createElement('div');
        info.className = 'app-info';
        info.style.textAlign = 'start';
        const nameEl = document.createElement('div');
        nameEl.className = 'app-name';
        nameEl.textContent = u.username || String(uid);
        const idEl = document.createElement('div');
        idEl.className = 'mono';
        idEl.textContent = String(uid);
        info.append(nameEl, idEl);

        const sw = document.createElement('span');
        sw.className = 'switch';
        const chk = document.createElement('input');
        chk.type = 'checkbox';
        chk.checked = state.setupAdminIds.has(uid);
        chk.addEventListener('change', () => {
          if (chk.checked) {
            state.setupAdminIds.add(uid);
            state.setupManagedIds.delete(uid);
          } else {
            state.setupAdminIds.delete(uid);
          }
          renderSetupWizard();
        });
        const sl = document.createElement('span');
        sl.className = 'slider';
        sw.append(chk, sl);
        row.append(info, sw);
        adminList.appendChild(row);
      });
    }

    // Step 3: Managed accounts picker (excludes selected Admins)
    const managedList = $('setup-managed-list');
    managedList.innerHTML = '';
    const candidates = state.setupUsers.filter((u) => !state.setupAdminIds.has(Number(u.user_id)));
    if (candidates.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'muted';
      empty.textContent = t('no_remaining_users');
      managedList.appendChild(empty);
    } else {
      candidates.forEach((u) => {
        const uid = Number(u.user_id);
        const row = document.createElement('label');
        row.className = 'app-item';
        row.style.cursor = 'pointer';
        const info = document.createElement('div');
        info.className = 'app-info';
        info.style.textAlign = 'start';
        const nameEl = document.createElement('div');
        nameEl.className = 'app-name';
        nameEl.textContent = u.username || String(uid);
        const idEl = document.createElement('div');
        idEl.className = 'mono';
        idEl.textContent = String(uid);
        info.append(nameEl, idEl);

        const sw = document.createElement('span');
        sw.className = 'switch';
        const chk = document.createElement('input');
        chk.type = 'checkbox';
        chk.checked = state.setupManagedIds.has(uid);
        chk.addEventListener('change', () => {
          if (chk.checked) state.setupManagedIds.add(uid);
          else state.setupManagedIds.delete(uid);
        });
        const sl = document.createElement('span');
        sl.className = 'slider';
        sw.append(chk, sl);
        row.append(info, sw);
        managedList.appendChild(row);
      });
    }
  }

  async function enterAppShell() {
    state.setupRequired = false;
    $('setup-screen').classList.add('hidden');
    $('auth-screen').classList.add('hidden');
    $('app-shell').classList.remove('hidden');
    await loadAllData(false);
    startPolling();
  }

  // ---------- Event Wiring ----------
  function wireEvents() {
    const toggleLang = () => {
      state.lang = state.lang === 'ar' ? 'en' : 'ar';
      localStorage.setItem(LANG_KEY, state.lang);
      applyLanguage();
    };
    $('lang-btn').addEventListener('click', toggleLang);
    $('auth-lang-btn').addEventListener('click', toggleLang);
    $('setup-lang-btn').addEventListener('click', toggleLang);

    // First-run onboarding wizard buttons
    $('setup-next-1').addEventListener('click', () => {
      showSetupErr('');
      const pin = $('setup-pin').value.trim();
      const conf = $('setup-pin-confirm').value.trim();
      if (pin.length < 4 || pin === '1234') {
        showSetupErr(t('pin_too_short'));
        return;
      }
      if (pin !== conf) {
        showSetupErr(t('pin_mismatch'));
        return;
      }
      state.setupStep = 2;
      renderSetupWizard();
    });

    $('setup-refresh-users-btn').addEventListener('click', () => fetchSetupUsers());
    $('setup-back-2').addEventListener('click', () => {
      showSetupErr('');
      if (!state.setupPinConfigured) {
        state.setupStep = 1;
        renderSetupWizard();
      }
    });
    $('setup-next-2').addEventListener('click', () => {
      showSetupErr('');
      if (state.setupAdminIds.size === 0) {
        showSetupErr(t('select_one_admin'));
        return;
      }
      // Pre-select remaining accounts as Managed for convenience
      state.setupUsers.forEach((u) => {
        const uid = Number(u.user_id);
        if (!state.setupAdminIds.has(uid)) state.setupManagedIds.add(uid);
      });
      state.setupStep = 3;
      renderSetupWizard();
    });
    $('setup-back-3').addEventListener('click', () => {
      showSetupErr('');
      state.setupStep = 2;
      renderSetupWizard();
    });
    $('setup-finish-btn').addEventListener('click', async () => {
      showSetupErr('');
      $('setup-finish-btn').disabled = true;
      try {
        const body = {
          admin_user_ids: Array.from(state.setupAdminIds),
          managed_user_ids: Array.from(state.setupManagedIds)
        };
        if (!state.setupPinConfigured) {
          body.pin = $('setup-pin').value.trim();
        }
        const res = await api('POST', '/api/v1/setup/complete', body);
        if (res.token) {
          saveToken(res.token, true);
        }
        showToast(t('saved_ok'), 'ok');
        await enterAppShell();
      } catch (err) {
        showSetupErr(err.message);
      } finally {
        $('setup-finish-btn').disabled = false;
      }
    });

    $('login-form').addEventListener('submit', async (e) => {
      e.preventDefault();
      $('auth-err').classList.add('hidden');
      const pin = $('pin-input').value.trim();
      const remember = $('remember-check').checked;
      $('login-btn').disabled = true;
      try {
        const res = await api('POST', '/api/v1/auth/login', { pin });
        saveToken(res.token, remember);
        if (res.must_change_pin) {
          state.loginPinTemp = pin;
          $('login-form').classList.add('hidden');
          $('rotate-pin-form').classList.remove('hidden');
          $('rotate-new-pin').focus();
        } else {
          await enterAppShell();
        }
      } catch (err) {
        $('auth-err').textContent = err.message;
        $('auth-err').classList.remove('hidden');
      } finally {
        $('login-btn').disabled = false;
      }
    });

    $('rotate-pin-form').addEventListener('submit', async (e) => {
      e.preventDefault();
      $('auth-err').classList.add('hidden');
      const newPin = $('rotate-new-pin').value.trim();
      try {
        await api('POST', '/api/v1/auth/pin', { current_pin: state.loginPinTemp, new_pin: newPin });
        const loginRes = await api('POST', '/api/v1/auth/login', { pin: newPin });
        saveToken(loginRes.token, $('remember-check').checked);
        state.loginPinTemp = '';
        showToast(t('saved_ok'), 'ok');
        await enterAppShell();
      } catch (err) {
        $('auth-err').textContent = err.message;
        $('auth-err').classList.remove('hidden');
      }
    });

    $('logout-btn').addEventListener('click', async () => {
      try { await api('POST', '/api/v1/auth/logout'); } catch (_) {}
      handleUnauthorized();
    });

    $('manage-accounts-shortcut').addEventListener('click', () => switchTab('users'));
    $('go-users-tab-btn').addEventListener('click', () => switchTab('users'));
    $('notif-nav-btn').addEventListener('click', () => {
      switchTab(state.activeTab === 'notifications' ? 'dashboard' : 'notifications');
    });

    // Notifications settings controls
    $('notif-enabled').addEventListener('change', (e) =>
      updateNotificationSettings({ enabled: e.target.checked }));
    $('notif-time-updates').addEventListener('change', (e) =>
      updateNotificationSettings({ time_updates: e.target.checked }));
    $('notif-app-access').addEventListener('change', (e) =>
      updateNotificationSettings({ app_access: e.target.checked }));
    $('notif-account-roles').addEventListener('change', (e) =>
      updateNotificationSettings({ account_roles: e.target.checked }));
    $('notif-security-pin').addEventListener('change', (e) =>
      updateNotificationSettings({ security_pin: e.target.checked }));
    $('notif-critical-warnings').addEventListener('change', (e) =>
      updateNotificationSettings({ critical_warnings: e.target.checked }));
    $('notif-lang-auto').addEventListener('click', () =>
      updateNotificationSettings({ language: 'auto' }));
    $('notif-lang-ar').addEventListener('click', () =>
      updateNotificationSettings({ language: 'ar' }));
    $('notif-lang-en').addEventListener('click', () =>
      updateNotificationSettings({ language: 'en' }));
    $('notif-test-btn').addEventListener('click', async () => {
      $('notif-test-btn').disabled = true;
      try {
        const res = await api('POST', '/api/v1/notifications/test', {});
        showToast(res.message || t('notif_test_sent'), 'ok');
      } catch (err) {
        showToast(err.message, 'err');
      } finally {
        $('notif-test-btn').disabled = false;
      }
    });

    // Bottom navigation
    document.querySelectorAll('.nav-btn').forEach((btn) => {
      btn.addEventListener('click', () => {
        if (state.pendingAppChangeCount > 0) {
          flushPendingAppChanges();
        }
        switchTab(btn.dataset.tab);
      });
    });

    // Users & Global Blocked Apps tab controls
    $('refresh-users-btn').addEventListener('click', () => refreshSystemUsers());
    $('global-block-form').addEventListener('submit', async (e) => {
      e.preventDefault();
      const tid = $('global-block-input').value.trim().toUpperCase();
      if (!/^[A-Z0-9]{4,16}$/.test(tid)) {
        showToast(t('invalid_tid'), 'err');
        return;
      }
      $('global-block-input').value = '';
      await updateGlobalBlockedApp(tid, true);
    });

    // Dashboard controls
    $('refresh-btn').addEventListener('click', () => loadAllData(false));

    $('terminate-btn').addEventListener('click', async () => {
      if (!confirm(t('confirm_terminate'))) return;
      try {
        const r = await api('POST', '/api/v1/apps/terminate');
        showToast(r.terminated ? t('terminated_ok') : t('no_fg_app'), r.terminated ? 'ok' : 'err');
        setTimeout(refreshStatusOnly, 1200);
      } catch (err) {
        showToast(err.message, 'err');
      }
    });

    $('lock-toggle-btn').addEventListener('click', async () => {
      const uState = getSelectedUserState();
      if (!uState || !state.selectedUid) return;
      const nextLock = !uState.manual_lock_active;
      try {
        await api('POST', `/api/v1/users/${state.selectedUid}/lock`, { locked: nextLock });
        showToast(nextLock ? t('lock_on') : t('lock_off'), 'ok');
        await refreshStatusOnly();
      } catch (err) {
        showToast(err.message, 'err');
      }
    });

    const grantBonus = async (secs) => {
      if (!state.selectedUid) return;
      try {
        await api('POST', `/api/v1/users/${state.selectedUid}/bonus`, { seconds: secs });
        showToast(t('bonus_ok'), 'ok');
        await refreshStatusOnly();
      } catch (err) {
        showToast(err.message, 'err');
      }
    };
    $('bonus-15-btn').addEventListener('click', () => grantBonus(900));
    $('bonus-30-btn').addEventListener('click', () => grantBonus(1800));

    // Current App Quick Timer
    const setAppTimerMinutes = async (mins) => {
      if (!state.selectedUid) return;
      if (!Number.isInteger(mins) || mins < 1 || mins > 1440) {
        showToast(t('invalid_minutes'), 'err');
        return;
      }
      const fg = state.status && state.status.foreground_app;
      const titleId = (fg && !fg.is_system_shell && fg.title_id) ? fg.title_id : '';
      try {
        await api('POST', `/api/v1/users/${state.selectedUid}/app-timer`, {
          title_id: titleId,
          seconds: mins * 60
        });
        showToast(t('app_timer_set_ok'), 'ok');
        await refreshStatusOnly();
      } catch (err) {
        showToast(err.message, 'err');
      }
    };

    document.querySelectorAll('.app-timer-preset').forEach((btn) => {
      btn.addEventListener('click', () => setAppTimerMinutes(parseInt(btn.dataset.min, 10)));
    });

    $('app-timer-custom-form').addEventListener('submit', async (e) => {
      e.preventDefault();
      const mins = parseInt($('app-timer-min-input').value || '0', 10);
      $('app-timer-min-input').value = '';
      await setAppTimerMinutes(mins);
    });

    $('app-timer-cancel-btn').addEventListener('click', async () => {
      if (!state.selectedUid) return;
      try {
        await api('POST', `/api/v1/users/${state.selectedUid}/app-timer`, { cancel: true });
        showToast(t('app_timer_cancel_ok'), 'ok');
        await refreshStatusOnly();
      } catch (err) {
        showToast(err.message, 'err');
      }
    });

    // Scheduled Account Lock Timer
    const setLockTimerMinutes = async (mins) => {
      if (!state.selectedUid) return;
      if (!Number.isInteger(mins) || mins < 1 || mins > 1440) {
        showToast(t('invalid_minutes'), 'err');
        return;
      }
      try {
        await api('POST', `/api/v1/users/${state.selectedUid}/lock-timer`, { seconds: mins * 60 });
        showToast(t('lock_timer_set_ok'), 'ok');
        await refreshStatusOnly();
      } catch (err) {
        showToast(err.message, 'err');
      }
    };

    document.querySelectorAll('.lock-timer-preset').forEach((btn) => {
      btn.addEventListener('click', () => setLockTimerMinutes(parseInt(btn.dataset.min, 10)));
    });

    $('lock-timer-custom-form').addEventListener('submit', async (e) => {
      e.preventDefault();
      const mins = parseInt($('lock-timer-min-input').value || '0', 10);
      $('lock-timer-min-input').value = '';
      await setLockTimerMinutes(mins);
    });

    $('lock-timer-cancel-btn').addEventListener('click', async () => {
      if (!state.selectedUid) return;
      try {
        await api('POST', `/api/v1/users/${state.selectedUid}/lock-timer`, { cancel: true });
        showToast(t('lock_timer_cancel_ok'), 'ok');
        await refreshStatusOnly();
      } catch (err) {
        showToast(err.message, 'err');
      }
    });

    // Apps tab controls
    $('apps-save-now-btn').addEventListener('click', () => flushPendingAppChanges());
    $('mode-blacklist-btn').addEventListener('click', async () => {
      if (state.pendingAppChangeCount > 0) await flushPendingAppChanges();
      await savePolicyMutation((up) => {
        up.app_filter_mode = 'blacklist';
        up.default_action = 'allow';
      });
    });
    $('mode-whitelist-btn').addEventListener('click', async () => {
      if (state.pendingAppChangeCount > 0) await flushPendingAppChanges();
      await savePolicyMutation((up) => {
        up.app_filter_mode = 'whitelist';
        up.default_action = 'block';
      });
    });

    $('browser-block-toggle').addEventListener('change', (e) => {
      const wantBlocked = e.target.checked;
      queueAppPolicyChange((up) => {
        const isWL = up.app_filter_mode === 'whitelist';
        if (isWL) {
          const set = new Set(up.allowed_apps || []);
          if (wantBlocked) set.delete(BROWSER_TID);
          else set.add(BROWSER_TID);
          up.allowed_apps = Array.from(set).sort();
        } else {
          const set = new Set(up.blocked_apps || []);
          if (wantBlocked) set.add(BROWSER_TID);
          else set.delete(BROWSER_TID);
          up.blocked_apps = Array.from(set).sort();
        }
      });
    });

    $('app-search').addEventListener('input', (e) => {
      state.appSearch = e.target.value;
      renderAppsTab();
    });

    document.querySelectorAll('.chip').forEach((chip) => {
      chip.addEventListener('click', () => {
        state.appFilter = chip.dataset.filter;
        document.querySelectorAll('.chip').forEach((c) => c.classList.toggle('active', c === chip));
        renderAppsTab();
      });
    });

    $('refresh-apps-btn').addEventListener('click', async () => {
      try {
        const r = await api('GET', '/api/v1/system/apps?refresh=1');
        state.installedApps = r.apps || [];
        renderAppsTab();
        showToast(t('saved_ok'), 'ok');
      } catch (err) {
        showToast(err.message, 'err');
      }
    });

    $('manual-app-form').addEventListener('submit', async (e) => {
      e.preventDefault();
      const tid = $('manual-tid-input').value.trim().toUpperCase();
      if (!/^[A-Z0-9]{4,16}$/.test(tid)) {
        showToast(t('invalid_tid'), 'err');
        return;
      }
      $('manual-tid-input').value = '';
      await toggleAppInActiveList(tid, true);
    });

    // Time & Schedule form
    $('daily-unlimited').addEventListener('change', syncTimeFormControls);
    $('session-unlimited').addEventListener('change', syncTimeFormControls);
    $('fulltime-toggle').addEventListener('change', syncTimeFormControls);

    $('time-form').addEventListener('submit', async (e) => {
      e.preventDefault();
      const dailyMin = $('daily-unlimited').checked
        ? 0
        : Math.max(0, parseInt($('daily-limit-min').value || '0', 10));
      const sessionMin = $('session-unlimited').checked
        ? 0
        : Math.max(0, parseInt($('session-limit-min').value || '0', 10));
      const cooldownMin = Math.max(0, parseInt($('cooldown-min').value || '0', 10));
      const isFullTime = $('fulltime-toggle').checked;
      const startMin = hhmmToMin($('sched-start').value);
      const endMin = hhmmToMin($('sched-end').value);
      const tzOffset = -new Date().getTimezoneOffset();

      await savePolicyMutation((up) => {
        up.daily_total_limit_sec = dailyMin * 60;
        up.session_limit_sec = sessionMin * 60;
        up.cooldown_duration_sec = cooldownMin * 60;
        up.schedule_enabled = !isFullTime;
        up.allowed_start_min = startMin;
        up.allowed_end_min = endMin;
        up.tz_offset_min = tzOffset;
      });
      renderTimeTab();
    });

    $('sync-time-btn').addEventListener('click', async () => {
      try {
        const unixSec = Math.floor(Date.now() / 1000);
        await api('POST', '/api/v1/time/sync', { unix_sec: unixSec });
        showToast(t('clock_synced'), 'ok');
        await refreshStatusOnly();
      } catch (err) {
        showToast(err.message, 'err');
      }
    });

    $('change-pin-form').addEventListener('submit', async (e) => {
      e.preventDefault();
      const curPin = $('cur-pin').value.trim();
      const nextPin = $('next-pin').value.trim();
      try {
        await api('POST', '/api/v1/auth/pin', { current_pin: curPin, new_pin: nextPin });
        $('cur-pin').value = '';
        $('next-pin').value = '';
        showToast(t('pin_changed_ok'), 'ok');
        handleUnauthorized();
      } catch (err) {
        showToast(err.message, 'err');
      }
    });

    $('shutdown-btn').addEventListener('click', async () => {
      if (!confirm(t('confirm_shutdown'))) return;
      try {
        await api('POST', '/api/v1/system/shutdown');
        setConnState(false);
        stopPolling();
        showToast('PS4Guard shutting down...', 'ok');
      } catch (err) {
        showToast(err.message, 'err');
      }
    });

    $('refresh-audit-btn').addEventListener('click', async () => {
      try {
        const r = await api('GET', '/api/v1/audit?limit=50');
        state.auditEvents = r.events || [];
        renderAuditTab();
      } catch (err) {
        showToast(err.message, 'err');
      }
    });
  }

  // ---------- Boot ----------
  async function bootApp() {
    wireEvents();
    applyLanguage();

    document.addEventListener('visibilitychange', () => {
      if (document.visibilityState === 'visible' && state.token) {
        refreshStatusOnly();
      }
    });

    if ('serviceWorker' in navigator) {
      navigator.serviceWorker.register('/sw.js').catch(() => {});
    }

    try {
      const authStatus = await api('GET', '/api/v1/auth/status');
      if (authStatus && authStatus.setup_required) {
        state.setupRequired = true;
        state.setupPinConfigured = !!authStatus.pin_configured;
        if (state.setupPinConfigured && !state.token) {
          $('auth-screen').classList.remove('hidden');
          return;
        }
        state.setupStep = state.setupPinConfigured ? 2 : 1;
        $('auth-screen').classList.add('hidden');
        $('app-shell').classList.add('hidden');
        $('setup-screen').classList.remove('hidden');
        await fetchSetupUsers();
        return;
      }
    } catch (_) {
      // Fall back to standard auth screen if status endpoint is momentarily unreachable.
    }

    if (state.token) {
      await enterAppShell();
    } else {
      $('auth-screen').classList.remove('hidden');
    }
  }

  bootApp();
})();
