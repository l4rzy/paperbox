// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

use paperbox::*;
use std::fs;
use std::path::PathBuf;
use std::process;
use std::sync::Arc;
use std::sync::atomic::{AtomicUsize, Ordering};
use std::time::{Duration, SystemTime, UNIX_EPOCH};

fn near(left: f64, right: f64) -> bool {
    (left - right).abs() < 1e-12
}

fn temp_cache_dir() -> PathBuf {
    let unique = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .expect("system clock is after the Unix epoch")
        .as_nanos();
    let directory =
        std::env::temp_dir().join(format!("paperbox-rust-cache-{}-{unique}", process::id()));
    fs::create_dir_all(&directory).expect("create temporary cache directory");
    directory
}

#[test]
fn model_defaults_match_the_c_api() {
    let launch = LaunchOptions::default();
    assert!(launch.binary.as_os_str().is_empty());
    assert!(launch.tess_data_directories.is_empty());
    assert!(launch.cache_root.as_os_str().is_empty());
    assert!(launch.bubblewrap.as_os_str().is_empty());

    let open = OpenOptions::default();
    assert_eq!(open.r#type, DocumentType::Pdf);
    assert!(open.password.is_empty());

    let render = PageRenderRequest::default();
    assert_eq!(render.page, 0);
    assert_eq!(render.width, 0);
    assert_eq!(render.height, 0);
    assert_eq!(render.tile, None);
    assert!(!render.include_links);
    assert_eq!(render.document_epoch, None);

    let epub = EpubLayoutSettings::default();
    assert_eq!(epub.font_size, 11);
    assert_eq!(epub.line_spacing, EpubLineSpacing::Normal);
    assert_eq!(epub.page_size, EpubPageSize::B5);
    assert_eq!(epub.font_family, EpubFontFamily::Default);
    assert!(!epub.ignore_builtin_css);
    assert!(epub.custom_css_base64.is_empty());

    let settings = DocumentSettings::default();
    assert_eq!(settings.graphics_antialiasing, 8);
    assert_eq!(settings.text_antialiasing, 8);
    assert_eq!(settings.image_quality, 0);
    assert!(settings.interpolate_images);
    assert_eq!(settings.memory_cache_bytes, 64 * 1024 * 1024);
    assert_eq!(settings.idle_trim_aggressiveness, IDLE_TRIM_BALANCED);
    assert_eq!(settings.paper_color_rgb, THEME_DEFAULT_BACKGROUND);
    assert_eq!(settings.epub, epub);
    assert!(!settings.form_javascript_enabled);
    assert!(!settings.overprint_simulation);
    assert_eq!(settings.document_theme, DocumentTheme::Default);

    let annotation = Annotation::default();
    assert_eq!(annotation.subtype, AnnotationType::Text);
    assert_eq!(annotation.color, 0xFFFF_FFFF);
    assert_eq!(annotation.flags, AnnotationFlags::NONE);
    assert_eq!(annotation.native_index, -1);
    assert_eq!(annotation.pdf_object_number, -1);
    assert!(annotation.extras.stamp_image.is_none());

    let profile = ExportProfile::default();
    assert_eq!(profile.id, ExportProfileId::Invalid);
    assert!(profile.synchronous);
    assert!(!profile.asynchronous);

    let export = ExportOptions::default();
    assert_eq!(export.profile_id, ExportProfileId::Invalid);
    assert!(export.pages.is_empty());

    let layer = SetLayerRequest::default();
    assert_eq!(layer.generation, 0);
    assert_eq!(layer.id, -1);
    assert!(!layer.selected);

    let sign = SignOptions::default();
    assert_eq!(sign.page, -1);
    assert_eq!(sign.existing_field_object_number, -1);
    assert_eq!(sign.appearance.elements, SignatureElements::DEFAULT);

    assert_eq!(FormValue::default(), FormValue::Text(String::new()));
}

#[test]
fn model_helpers_match_the_c_api() {
    assert!(is_editable_annotation_type(AnnotationType::Text));
    assert!(!is_editable_annotation_type(AnnotationType::Link));
    assert_eq!(
        annotation_flag_value(AnnotationFlags::LOCKED_CONTENTS),
        1 << 9
    );

    assert!(document_type_is_reflowable(DocumentType::Epub));
    assert!(document_type_is_reflowable(DocumentType::Mobi));
    assert!(document_type_is_reflowable(DocumentType::Kindle));
    assert!(!document_type_is_reflowable(DocumentType::Pdf));

    assert_eq!(
        document_type_to_mime(DocumentType::Pdf).unwrap(),
        "application/pdf"
    );
    assert_eq!(
        document_type_to_mime(DocumentType::Unknown).unwrap(),
        "application/octet-stream"
    );
    assert_eq!(
        document_type_from_mime("application/x-pdf"),
        DocumentType::Pdf
    );
    assert_eq!(
        document_type_from_mime("application/epub+zip"),
        DocumentType::Epub
    );
    assert_eq!(
        document_type_from_mime("application/xps"),
        DocumentType::Xps
    );
    assert_eq!(document_type_from_mime(""), DocumentType::Unknown);
    assert_eq!(document_type_from_mime("bad\0mime"), DocumentType::Unknown);

    let user = normalized_to_user_space(Point { x: 0.25, y: 0.25 }, 400.0, 800.0);
    assert!(near(user.x, 100.0) && near(user.y, 600.0));
    let normalized = user_space_to_normalized(Point { x: 500.0, y: 900.0 }, 400.0, 800.0);
    assert!(near(normalized.x, 1.0) && near(normalized.y, 0.0));
    let zero = user_space_to_normalized(Point { x: 100.0, y: 100.0 }, 0.0, 0.0);
    assert!(near(zero.x, 0.0) && near(zero.y, 0.0));

    assert_eq!(
        theme_background(DocumentTheme::Default),
        THEME_DEFAULT_BACKGROUND
    );
    assert_eq!(
        theme_background(DocumentTheme::Twilight),
        THEME_TWILIGHT_BACKGROUND
    );
    assert_eq!(theme_background(DocumentTheme::Dusk), THEME_DUSK_BACKGROUND);
    assert_eq!(theme_background(DocumentTheme::Dark), THEME_DARK_BACKGROUND);
    assert_eq!(theme_split_rgb(0x12_3456), (0x12, 0x34, 0x56));

    assert!(is_valid_epub_custom_css_base64(""));
    assert!(is_valid_epub_custom_css_base64("YQ=="));
    assert!(!is_valid_epub_custom_css_base64("!!!"));

    let layers = LayersResponse {
        generation: 1,
        entries: vec![LayerEntry {
            id: 0,
            depth: 0,
            name: "Layer".into(),
            r#type: LayerType::CheckBox,
            selected: true,
            locked: false,
        }],
    };
    assert!(is_valid_layers_response(&layers));
    let mut invalid = layers.clone();
    invalid.generation = 0;
    assert!(!is_valid_layers_response(&invalid));

    let mut sandbox = SandboxStatus {
        platform: "linux".into(),
        profile: "test".into(),
        protections: vec![
            ProtectionStatus {
                id: "linux.seccomp".into(),
                category: ProtectionCategory::Syscall,
                state: ProtectionState::Enforced,
                required: true,
                version: "1".into(),
                diagnostic: String::new(),
            },
            ProtectionStatus {
                id: "linux.network".into(),
                category: ProtectionCategory::Network,
                state: ProtectionState::Failed,
                required: true,
                version: String::new(),
                diagnostic: String::new(),
            },
        ],
        diagnostics: Vec::new(),
    };
    assert!(!sandbox.is_fully_hardened());
    assert!(sandbox.is_partially_active());
    sandbox.protections[1].state = ProtectionState::Enforced;
    assert!(sandbox.is_fully_hardened());
    assert!(!sandbox.is_partially_active());
    sandbox.platform.clear();
    assert!(!sandbox.is_fully_hardened());
    assert!(sandbox.is_partially_active());

    let native_profile = ExportProfile {
        id: ExportProfileId::Native,
        representation: ExportRepresentation::Native,
        content: ExportContent::LiveDocument,
        supported_flags: ExportFlags::PAGE_SELECTION | ExportFlags::INCLUDE_ANNOTATIONS,
        includes_unsaved_changes: true,
        synchronous: true,
        asynchronous: false,
        cancellation: ExportCancellation::QueuedOnly,
    };
    let formats = vec![OutputFormatInfo {
        id: "pdf".into(),
        mime_type: "application/pdf".into(),
        extensions: vec!["pdf".into()],
        profiles: vec![native_profile],
    }];
    let options = ExportOptions {
        format_id: "pdf".into(),
        profile_id: ExportProfileId::Native,
        pages: vec![0],
        flags: ExportFlags::PAGE_SELECTION | ExportFlags::INCLUDE_ANNOTATIONS,
    };
    let found = find_export_profile(&formats, &options, false, 1).unwrap();
    assert_eq!(found.id, ExportProfileId::Native);
    assert!(found.synchronous && !found.asynchronous);
    assert_eq!(
        find_export_profile(&formats, &options, true, 1)
            .unwrap_err()
            .code,
        Status::NotFound
    );

    let usage = CacheUsage {
        ocr_bytes: 10,
        epub_accelerator_bytes: 20,
        pdf_toc_bytes: 30,
        errors: 0,
    };
    assert_eq!(usage.total_bytes(), 60);
}

#[test]
fn client_lifecycle_and_unavailable_operations() {
    let client = Client::new().expect("create client");
    assert_eq!(client.state(), State::Stopped);
    assert!(!client.is_connected());
    assert_eq!(client.restart_count(), 0);
    assert_eq!(client.document_epoch(), 0);
    assert!(!client.uses_system_mupdf());
    assert_eq!(client.worker_memory_bytes(), None);

    assert!(!client.sandbox_status().unwrap().is_fully_hardened());
    assert!(client.engine_version().is_ok());

    let wakeups = Arc::new(AtomicUsize::new(0));
    let first = Arc::clone(&wakeups);
    client
        .set_event_wakeup(move || {
            first.fetch_add(1, Ordering::Relaxed);
        })
        .unwrap();
    let second = Arc::clone(&wakeups);
    client
        .set_event_wakeup(move || {
            second.fetch_add(1, Ordering::Relaxed);
        })
        .unwrap();
    client.clear_event_wakeup().unwrap();
    assert_eq!(wakeups.load(Ordering::Relaxed), 0);

    assert!(client.take_events().unwrap().is_empty());
    assert_eq!(
        client.resolve_link("bad\0uri").unwrap_err().code,
        Status::InvalidRequest
    );
    assert_eq!(
        client
            .submit_ocr_page(0, "eng\0", OCR_BALANCED_DPI)
            .unwrap_err()
            .code,
        Status::InvalidRequest
    );
    assert!(!client.modify_annotation(0, "bad\0handle", &Annotation::default(), false));

    let request = PageRenderRequest::default();
    let mut job = client.render_async(&request).unwrap();
    assert!(job.wait_for(Duration::from_secs(1)));
    assert_eq!(job.take_result().unwrap_err().code, Status::Unavailable);
    assert_eq!(job.take_result().unwrap_err().code, Status::InvalidRequest);

    let mut cancelled = client.render_async(&request).unwrap();
    cancelled.cancel();
    assert_eq!(cancelled.take_result().unwrap_err().code, Status::Cancelled);

    let provider_called = Arc::new(AtomicUsize::new(0));
    let called = Arc::clone(&provider_called);
    let response = client
        .sign_to_file(
            &SignOptions::default(),
            move |_| {
                called.fetch_add(1, Ordering::Relaxed);
                CmsResult::success(vec![1, 2, 3])
            },
            std::path::Path::new("signed.pdf"),
        )
        .unwrap();
    assert_eq!(response.result, SigningResult::GenericError);
    assert_eq!(provider_called.load(Ordering::Relaxed), 0);

    client.stop();
    assert_eq!(client.state(), State::Stopped);
    assert!(!client.is_connected());
}

#[test]
fn ocr_cache_round_trip() {
    let directory = temp_cache_dir();
    let boxes = vec![TextBox {
        text: "hello".into(),
        left: 0.1,
        top: 0.2,
        right: 0.3,
        bottom: 0.4,
        end_of_line: true,
    }];
    assert!(store_cached_ocr(
        &directory,
        "abc",
        0,
        "eng",
        OCR_BALANCED_DPI,
        &boxes
    ));

    let loaded = load_cached_ocr(&directory, "abc", 0, "eng", OCR_BALANCED_DPI).expect("cache hit");
    assert_eq!(loaded.len(), 1);
    assert_eq!(loaded[0].text, "hello");
    assert!(near(loaded[0].left, 0.1));
    assert!(near(loaded[0].top, 0.2));
    assert!(near(loaded[0].right, 0.3));
    assert!(near(loaded[0].bottom, 0.4));
    assert!(!loaded[0].end_of_line);

    let usage = measure_cache_usage(&directory);
    assert_eq!(usage.errors, 0);
    assert!(usage.ocr_bytes > 0);
    assert!(usage.total_bytes() >= usage.ocr_bytes);

    let cleanup = clear_caches(&directory, CacheKind::Ocr);
    assert_eq!(cleanup.errors, 0);
    assert!(cleanup.files_removed > 0);
    assert!(load_cached_ocr(&directory, "abc", 0, "eng", OCR_BALANCED_DPI).is_none());

    fs::remove_dir(directory.join("ocr")).expect("remove empty OCR cache directory");
    fs::remove_dir(&directory).expect("remove temporary cache root");
}
